#include "csv/streaming/websocket_server.h"
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/lexical_cast.hpp>
#include <chrono>
#include <random>
#include <sstream>
#include <iomanip>

using namespace std::chrono;

namespace csv {
namespace streaming {

WebSocketServer::WebSocketServer(const ServerConfig& config)
    : config_(config),
      io_context_(nullptr),
      ssl_context_(nullptr),
      acceptor_(nullptr),
      running_(false) {
}

WebSocketServer::~WebSocketServer() {
    stop();
}

void WebSocketServer::start() {
    if (running_) {
        return;
    }

    running_ = true;

    // Create IO context
    io_context_ = std::make_unique<net::io_context>();

    // Initialize SSL if enabled
    if (config_.ssl_enabled) {
        init_ssl_context();
    }

    // Create acceptor
    tcp::endpoint endpoint(tcp::v4(), config_.port);
    acceptor_ = std::make_unique<tcp::acceptor>(*io_context_, endpoint);

    // Start accepting connections
    do_accept();

    // Start server thread
    server_thread_ = std::thread([this]() {
        try {
            io_context_->run();
        } catch (const std::exception& e) {
            std::cerr << "WebSocket server thread exception: " << e.what() << std::endl;
        }
    });
}

void WebSocketServer::stop() {
    if (!running_) {
        return;
    }

    running_ = false;

    // Stop IO context
    if (io_context_) {
        io_context_->stop();
    }

    // Join server thread
    if (server_thread_.joinable()) {
        server_thread_.join();
    }

    // Close all sessions
    {
        std::lock_guard<std::mutex> lock(sessions_mutex_);
        for (auto& pair : sessions_) {
            beast::error_code ec;
            pair.second->ws_.close(websocket::close_code::normal, ec);
        }
        sessions_.clear();
    }
}

void WebSocketServer::do_accept() {
    acceptor_->async_accept(
        [this](beast::error_code ec, tcp::socket socket) {
            if (ec) {
                std::cerr << "Accept error: " << ec.message() << std::endl;
            } else {
                // Create and run a new session
                auto session = std::make_shared<Session>(std::move(socket), *this);
                session->run();
            }

            // Continue accepting connections
            if (running_) {
                do_accept();
            }
        });
}

void WebSocketServer::init_ssl_context() {
    ssl_context_ = std::make_unique<net::ssl::context>(net::ssl::context::tls_server);

    // Load certificate and private key
    try {
        ssl_context_->use_certificate_chain_file(config_.ssl_cert_path);
        ssl_context_->use_private_key_file(config_.ssl_key_path, net::ssl::context::pem);
        ssl_context_->set_options(net::ssl::context::default_workarounds |
                                 net::ssl::context::no_sslv2 |
                                 net::ssl::context::no_sslv3);
    } catch (const std::exception& e) {
        throw WebSocketException("Failed to initialize SSL: " + std::string(e.what()));
    }
}

void WebSocketServer::send_message(const Message& message) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    for (auto& pair : sessions_) {
        pair.second->send(message);
    }
}

void WebSocketServer::send_message(const std::string& client_id, const Message& message) {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    auto it = sessions_.find(client_id);
    if (it != sessions_.end()) {
        it->second->send(message);
    }
}

void WebSocketServer::set_connection_callback(ConnectionCallback callback) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    connection_callback_ = callback;
}

void WebSocketServer::set_message_callback(MessageCallback callback) {
    std::lock_guard<std::mutex> lock(callbacks_mutex_);
    message_callback_ = callback;
}

size_t WebSocketServer::get_client_count() const {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    return sessions_.size();
}

std::vector<std::string> WebSocketServer::get_client_ids() const {
    std::lock_guard<std::mutex> lock(sessions_mutex_);
    std::vector<std::string> client_ids;
    for (const auto& pair : sessions_) {
        client_ids.push_back(pair.first);
    }
    return client_ids;
}

std::string WebSocketServer::message_to_json(const Message& message) const {
    boost::property_tree::ptree pt;
    pt.put("type", message.type);
    pt.put("payload", message.payload);
    pt.put("timestamp", message.timestamp);

    std::ostringstream oss;
    boost::property_tree::json_parser::write_json(oss, pt, false);
    return oss.str();
}

WebSocketServer::Message WebSocketServer::json_to_message(const std::string& json_str) const {
    Message message;

    try {
        std::istringstream iss(json_str);
        boost::property_tree::ptree pt;
        boost::property_tree::json_parser::read_json(iss, pt);

        message.type = pt.get<std::string>("type");
        message.payload = pt.get<std::string>("payload");
        message.timestamp = pt.get<uint64_t>("timestamp", 0);
    } catch (const std::exception& e) {
        throw WebSocketException("Failed to parse JSON message: " + std::string(e.what()));
    }

    return message;
}

// Session implementation

void WebSocketServer::Session::run() {
    // Add session to server's session map
    {
        std::lock_guard<std::mutex> lock(server_.sessions_mutex_);
        server_.sessions_[client_id_] = shared_from_this();
    }

    // Notify connection callback
    {
        std::lock_guard<std::mutex> lock(server_.callbacks_mutex_);
        if (server_.connection_callback_) {
            server_.connection_callback_(client_id_);
        }
    }

    // Start accepting WebSocket handshake
    do_accept();
}

void WebSocketServer::Session::do_accept() {
    ws_.async_accept(
        [self = shared_from_this()](beast::error_code ec) {
            self->on_accept(ec);
        });
}

void WebSocketServer::Session::on_accept(beast::error_code ec) {
    if (ec) {
        std::cerr << "WebSocket accept error: " << ec.message() << std::endl;
        on_close(ec);
        return;
    }

    // Start reading messages
    do_read();
}

void WebSocketServer::Session::do_read() {
    ws_.async_read(
        buffer_,
        [self = shared_from_this()](beast::error_code ec, std::size_t bytes_transferred) {
            self->on_read(ec, bytes_transferred);
        });
}

void WebSocketServer::Session::on_read(beast::error_code ec, std::size_t bytes_transferred) {
    boost::ignore_unused(bytes_transferred);

    if (ec) {
        if (ec == websocket::error::closed) {
            on_close(ec);
        } else {
            std::cerr << "WebSocket read error: " << ec.message() << std::endl;
            on_close(ec);
        }
        return;
    }

    // Process the message
    std::string message_str = beast::buffers_to_string(buffer_.data());
    buffer_.consume(buffer_.size());

    try {
        Message message = server_.json_to_message(message_str);

        // Notify message callback
        {
            std::lock_guard<std::mutex> lock(server_.callbacks_mutex_);
            if (server_.message_callback_) {
                server_.message_callback_(client_id_, message);
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "Failed to process WebSocket message: " << e.what() << std::endl;
        // Send error response
        Message error_msg;
        error_msg.type = "error";
        error_msg.payload = "Failed to parse message: " + std::string(e.what());
        error_msg.timestamp = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
        send(error_msg);
    }

    // Continue reading
    do_read();
}

void WebSocketServer::Session::send(const Message& message) {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    
    // If queue is full, drop the oldest message
    if (message_queue_.size() >= server_.config_.max_queue_size) {
        message_queue_.pop();
    }

    message_queue_.push(message);

    // If not currently writing, start writing
    if (!writing_) {
        do_write(message_queue_.front());
        message_queue_.pop();
    }
}

void WebSocketServer::Session::do_write(Message message) {
    writing_ = true;

    std::string json_str = server_.message_to_json(message);

    ws_.async_write(
        net::buffer(json_str),
        [self = shared_from_this(), message](beast::error_code ec, std::size_t bytes_transferred) {
            boost::ignore_unused(bytes_transferred);
            self->on_write(ec, bytes_transferred, false);
        });
}

void WebSocketServer::Session::on_write(beast::error_code ec, std::size_t bytes_transferred, bool close) {
    boost::ignore_unused(bytes_transferred);

    writing_ = false;

    if (ec) {
        std::cerr << "WebSocket write error: " << ec.message() << std::endl;
        on_close(ec);
        return;
    }

    if (close) {
        ws_.async_close(websocket::close_code::normal,
            [self = shared_from_this()](beast::error_code ec) {
                self->on_close(ec);
            });
        return;
    }

    // Check if there are more messages to send
    std::lock_guard<std::mutex> lock(queue_mutex_);
    if (!message_queue_.empty()) {
        do_write(message_queue_.front());
        message_queue_.pop();
    }
}

void WebSocketServer::Session::on_close(beast::error_code ec) {
    boost::ignore_unused(ec);

    // Remove session from server's session map
    {
        std::lock_guard<std::mutex> lock(server_.sessions_mutex_);
        server_.sessions_.erase(client_id_);
    }

    // Notify connection closed (if callback exists)
    {
        std::lock_guard<std::mutex> lock(server_.callbacks_mutex_);
        if (server_.connection_callback_) {
            server_.connection_callback_("closed:" + client_id_);
        }
    }
}

std::string WebSocketServer::Session::generate_client_id() {
    // Generate a unique client ID using timestamp and random number
    auto now = system_clock::now();
    auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count();
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 999999);
    int random = dis(gen);

    std::ostringstream oss;
    oss << std::setw(13) << std::setfill('0') << ms;
    oss << std::setw(6) << std::setfill('0') << random;

    return oss.str();
}

} // namespace streaming
} // namespace csv