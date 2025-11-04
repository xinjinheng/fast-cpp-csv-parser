#ifndef WEBSOCKET_SERVER_H
#define WEBSOCKET_SERVER_H

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/websocket.hpp>
#include <memory>
#include <string>
#include <vector>
#include <mutex>
#include <atomic>
#include <thread>
#include <functional>

namespace csv {
namespace streaming {

namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
namespace net = boost::asio;
using tcp = boost::asio::ip::tcp;

class WebSocketServer {
public:
    struct ServerConfig {
        std::string host = "0.0.0.0";
        uint16_t port = 8081;
        bool ssl_enabled = false;
        std::string ssl_cert_path = "";
        std::string ssl_key_path = "";
        size_t max_queue_size = 1000;
    };

    struct Message {
        std::string type;
        std::string payload;
        uint64_t timestamp = 0;
    };

    using ConnectionCallback = std::function<void(const std::string&)>;
    using MessageCallback = std::function<void(const std::string&, const Message&)>;

    explicit WebSocketServer(const ServerConfig& config);
    ~WebSocketServer();

    WebSocketServer(const WebSocketServer&) = delete;
    WebSocketServer& operator=(const WebSocketServer&) = delete;

    // Start the WebSocket server
    void start();

    // Stop the WebSocket server
    void stop();

    // Send a message to all connected clients
    void send_message(const Message& message);

    // Send a message to a specific client
    void send_message(const std::string& client_id, const Message& message);

    // Set callback for new connections
    void set_connection_callback(ConnectionCallback callback);

    // Set callback for incoming messages
    void set_message_callback(MessageCallback callback);

    // Get number of connected clients
    size_t get_client_count() const;

    // Get list of connected client IDs
    std::vector<std::string> get_client_ids() const;

private:
    class Session : public std::enable_shared_from_this<Session> {
    public:
        explicit Session(tcp::socket socket, WebSocketServer& server)
            : ws_(std::move(socket)), server_(server) {
            client_id_ = generate_client_id();
        }

        void run();
        void send(const Message& message);
        std::string get_client_id() const { return client_id_; }

    private:
        void do_accept();
        void on_accept(beast::error_code ec);
        void do_read();
        void on_read(beast::error_code ec, std::size_t bytes_transferred);
        void do_write(Message message);
        void on_write(beast::error_code ec, std::size_t bytes_transferred, bool close);
        void on_close(beast::error_code ec);

        std::string generate_client_id();

        websocket::stream<tcp::socket> ws_;
        WebSocketServer& server_;
        std::string client_id_;
        beast::flat_buffer buffer_;
        std::queue<Message> message_queue_;
        std::mutex queue_mutex_;
        std::atomic<bool> writing_;
    };

    void do_accept();
    void init_ssl_context();
    std::string message_to_json(const Message& message) const;
    Message json_to_message(const std::string& json_str) const;

    ServerConfig config_;
    std::unique_ptr<net::io_context> io_context_;
    std::unique_ptr<net::ssl::context> ssl_context_;
    std::unique_ptr<tcp::acceptor> acceptor_;
    std::thread server_thread_;
    std::atomic<bool> running_;

    std::map<std::string, std::shared_ptr<Session>> sessions_;
    mutable std::mutex sessions_mutex_;

    ConnectionCallback connection_callback_;
    MessageCallback message_callback_;
    mutable std::mutex callbacks_mutex_;
};

class WebSocketException : public std::runtime_error {
public:
    explicit WebSocketException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace streaming
} // namespace csv

#endif // WEBSOCKET_SERVER_H