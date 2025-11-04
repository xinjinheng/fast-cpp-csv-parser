#include "csv/streaming/stream_parser.h"
#include "csv/core/csv_reader.h"
#include "csv/streaming/rule_engine.h"
#include <boost/asio/ssl.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ip/udp.hpp>
#include <boost/asio/posix/stream_descriptor.hpp>
#include <boost/asio/read.hpp>
#include <boost/asio/write.hpp>
#include <boost/asio/buffer.hpp>
#include <boost/filesystem.hpp>
#include <fstream>
#include <iostream>
#include <chrono>
#include <algorithm>

using boost::asio::ip::tcp;
using boost::asio::ip::udp;
using namespace std::chrono;

namespace csv {
namespace streaming {

StreamParser::StreamParser(const StreamConfig& config)
    : config_(config),
      rule_engine_(nullptr),
      io_context_(nullptr),
      ssl_context_(nullptr),
      tcp_socket_(nullptr),
      udp_socket_(nullptr),
      pipe_descriptor_(nullptr),
      file_stream_(nullptr),
      running_(false),
      auto_adapt_schema_(true),
      line_number_(0) {
}

StreamParser::~StreamParser() {
    stop();
}

void StreamParser::start() {
    if (running_) {
        return;
    }

    running_ = true;

    // Initialize the appropriate stream based on type
    switch (config_.stream_type) {
        case StreamType::TCP:
            init_tcp_socket();
            break;
        case StreamType::UDP:
            init_udp_socket();
            break;
        case StreamType::PIPE:
            init_pipe();
            break;
        case StreamType::FILE:
            init_file();
            break;
        default:
            throw StreamParserException("Unsupported stream type");
    }

    // Start read and parse threads
    read_thread_ = std::thread(&StreamParser::read_loop, this);
    parse_thread_ = std::thread(&StreamParser::parse_loop, this);
}

void StreamParser::stop() {
    if (!running_) {
        return;
    }

    running_ = false;

    // Notify threads to stop
    queue_cv_.notify_all();

    // Join threads
    if (read_thread_.joinable()) {
        read_thread_.join();
    }
    if (parse_thread_.joinable()) {
        parse_thread_.join();
    }

    // Cleanup resources
    if (io_context_) {
        io_context_->stop();
    }
}

void StreamParser::set_rule_engine(std::shared_ptr<RuleEngine> rule_engine) {
    rule_engine_ = rule_engine;
}

void StreamParser::set_parse_callback(ParseCallback callback) {
    parse_callback_ = callback;
}

void StreamParser::set_error_callback(ErrorCallback callback) {
    error_callback_ = callback;
}

void StreamParser::set_schema_change_callback(SchemaChangeCallback callback) {
    schema_change_callback_ = callback;
}

void StreamParser::set_auto_adapt_schema(bool auto_adapt) {
    auto_adapt_schema_ = auto_adapt;
}

std::vector<std::string> StreamParser::get_current_schema() const {
    std::lock_guard<std::mutex> lock(schema_mutex_);
    return current_schema_;
}

StreamParser::Statistics StreamParser::get_statistics() const {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    return stats_;
}

void StreamParser::init_tcp_socket() {
    io_context_ = std::make_unique<boost::asio::io_context>();

    if (config_.ssl_enabled) {
        init_ssl_context();
        tcp_socket_ = std::make_unique<boost::asio::ssl::stream<tcp::socket>>(*io_context_, *ssl_context_);
    } else {
        tcp_socket_ = std::make_unique<tcp::socket>(*io_context_);
    }

    // Resolve the host and port
    tcp::resolver resolver(*io_context_);
    auto endpoints = resolver.resolve(config_.host, std::to_string(config_.port));

    // Connect to the server
    boost::asio::connect(tcp_socket_->lowest_layer(), endpoints);

    // Perform SSL handshake if needed
    if (config_.ssl_enabled) {
        boost::asio::ssl::stream<tcp::socket>& ssl_stream = static_cast<boost::asio::ssl::stream<tcp::socket>&>(*tcp_socket_);
        ssl_stream.handshake(boost::asio::ssl::stream_base::client);
    }
}

void StreamParser::init_udp_socket() {
    io_context_ = std::make_unique<boost::asio::io_context>();
    udp_socket_ = std::make_unique<udp::socket>(*io_context_, udp::endpoint(udp::v4(), config_.port));
}

void StreamParser::init_pipe() {
    io_context_ = std::make_unique<boost::asio::io_context>();

    // Create or open the pipe
    boost::system::error_code ec;
    boost::filesystem::path pipe_path(config_.pipe_path);

    // Check if pipe exists
    if (!boost::filesystem::exists(pipe_path)) {
        // Create the pipe
        if (mkfifo(pipe_path.c_str(), 0666) == -1) {
            throw StreamParserException("Failed to create pipe: " + std::string(strerror(errno)));
        }
    }

    // Open the pipe for reading
    int pipe_fd = open(pipe_path.c_str(), O_RDONLY | O_NONBLOCK);
    if (pipe_fd == -1) {
        throw StreamParserException("Failed to open pipe: " + std::string(strerror(errno)));
    }

    pipe_descriptor_ = std::make_unique<boost::asio::posix::stream_descriptor>(*io_context_, pipe_fd);
}

void StreamParser::init_file() {
    if (config_.file_path.empty()) {
        throw StreamParserException("File path is empty");
    }

    file_stream_ = std::make_unique<std::ifstream>(config_.file_path, std::ios::binary);
    if (!file_stream_->is_open()) {
        throw StreamParserException("Failed to open file: " + config_.file_path);
    }
}

void StreamParser::init_ssl_context() {
    ssl_context_ = std::make_unique<boost::asio::ssl::context>(boost::asio::ssl::context::tls_client);

    // Load certificate and private key
    if (!config_.ssl_cert_path.empty()) {
        ssl_context_->use_certificate_file(config_.ssl_cert_path, boost::asio::ssl::context::pem);
    }
    if (!config_.ssl_key_path.empty()) {
        ssl_context_->use_private_key_file(config_.ssl_key_path, boost::asio::ssl::context::pem);
    }

    // Disable certificate verification (for testing only)
    ssl_context_->set_verify_mode(boost::asio::ssl::verify_none);
}

void StreamParser::read_loop() {
    try {
        std::vector<char> buffer(config_.buffer_size);

        while (running_) {
            boost::system::error_code ec;
            size_t bytes_read = 0;

            switch (config_.stream_type) {
                case StreamType::TCP:
                    if (config_.ssl_enabled) {
                        boost::asio::ssl::stream<tcp::socket>& ssl_stream = static_cast<boost::asio::ssl::stream<tcp::socket>&>(*tcp_socket_);
                        bytes_read = boost::asio::read(ssl_stream, boost::asio::buffer(buffer), ec);
                    } else {
                        bytes_read = boost::asio::read(*tcp_socket_, boost::asio::buffer(buffer), ec);
                    }
                    break;

                case StreamType::UDP:
                    udp::endpoint sender_endpoint;
                    bytes_read = udp_socket_->receive_from(boost::asio::buffer(buffer), sender_endpoint, 0, ec);
                    break;

                case StreamType::PIPE:
                    bytes_read = boost::asio::read(*pipe_descriptor_, boost::asio::buffer(buffer), ec);
                    break;

                case StreamType::FILE:
                    if (file_stream_->eof()) {
                        // End of file, wait for more data or stop
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        continue;
                    }
                    file_stream_->read(buffer.data(), buffer.size());
                    bytes_read = file_stream_->gcount();
                    if (bytes_read == 0) {
                        // No more data, wait
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        continue;
                    }
                    ec = boost::system::error_code();
                    break;

                default:
                    throw StreamParserException("Unsupported stream type");
            }

            if (ec) {
                if (ec == boost::asio::error::eof || ec == boost::asio::error::connection_reset) {
                    // Connection closed, stop reading
                    running_ = false;
                    break;
                } else {
                    // Other errors
                    if (error_callback_) {
                        error_callback_("Read error: " + ec.message(), line_number_);
                    }
                    // Wait a bit before retrying
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    continue;
                }
            }

            if (bytes_read > 0) {
                // Update statistics
                {
                    std::lock_guard<std::mutex> lock(stats_mutex_);
                    stats_.bytes_processed += bytes_read;
                }

                // Process the buffer
                process_buffer(std::vector<char>(buffer.begin(), buffer.begin() + bytes_read));
            }
        }
    } catch (const std::exception& e) {
        if (error_callback_) {
            error_callback_("Read loop exception: " + std::string(e.what()), line_number_);
        }
        running_ = false;
    }
}

void StreamParser::process_buffer(const std::vector<char>& buffer) {
    std::lock_guard<std::mutex> lock(partial_line_mutex_);
    std::string data(buffer.begin(), buffer.end());

    // Append to partial line
    partial_line_ += data;

    // Split into lines
    size_t pos = 0;
    while ((pos = partial_line_.find('\n')) != std::string::npos) {
        std::string line = partial_line_.substr(0, pos);
        
        // Remove carriage return if present
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        // Add line to queue
        {
            std::lock_guard<std::mutex> queue_lock(queue_mutex_);
            if (line_queue_.size() < config_.max_queue_size) {
                line_queue_.push(std::move(line));
                queue_cv_.notify_one();
            } else {
                // Queue is full, drop the line
                if (error_callback_) {
                    error_callback_("Line queue is full, dropping line", line_number_);
                }
            }
        }

        // Update statistics
        {
            std::lock_guard<std::mutex> stats_lock(stats_mutex_);
            stats_.total_lines++;
        }

        partial_line_.erase(0, pos + 1);
        line_number_++;
    }
}

void StreamParser::parse_loop() {
    try {
        while (running_) {
            std::string line;

            // Get line from queue
            {
                std::unique_lock<std::mutex> lock(queue_mutex_);
                queue_cv_.wait(lock, [this] { return !running_ || !line_queue_.empty(); });

                if (!running_ && line_queue_.empty()) {
                    break;
                }

                if (!line_queue_.empty()) {
                    line = std::move(line_queue_.front());
                    line_queue_.pop();
                }
            }

            if (line.empty()) {
                continue;
            }

            // Process the line
            process_line(line, line_number_);
        }
    } catch (const std::exception& e) {
        if (error_callback_) {
            error_callback_("Parse loop exception: " + std::string(e.what()), line_number_);
        }
        running_ = false;
    }
}

void StreamParser::process_line(const std::string& line, uint64_t line_number) {
    if (line.empty()) {
        return;
    }

    // Parse the line into fields
    CSVReader reader(line.begin(), line.end());
    auto row = reader.read_row();
    if (!row) {
        if (error_callback_) {
            error_callback_("Failed to parse line", line_number);
        }
        {
            std::lock_guard<std::mutex> lock(stats_mutex_);
            stats_.invalid_lines++;
        }
        return;
    }

    std::vector<std::string> fields = row.value();

    // Check for schema change
    bool schema_changed = detect_schema_change(fields);

    // Validate the line if we have a rule engine
    std::vector<std::string> errors;
    bool is_valid = true;

    if (rule_engine_) {
        is_valid = rule_engine_->validate(fields, errors);
    }

    // Create parse result
    ParseResult result;
    result.fields = fields;
    result.errors = errors;
    result.is_valid = is_valid;
    result.line_number = line_number;
    result.timestamp = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();

    // Call callback
    if (parse_callback_) {
        parse_callback_(result);
    }

    // Update statistics
    {
        std::lock_guard<std::mutex> lock(stats_mutex_);
        if (is_valid) {
            stats_.valid_lines++;
        } else {
            stats_.invalid_lines++;
        }
    }
}

bool StreamParser::detect_schema_change(const std::vector<std::string>& fields) {
    std::lock_guard<std::mutex> lock(schema_mutex_);

    // If we don't have a schema yet, set it and return false (no change)
    if (current_schema_.empty()) {
        current_schema_ = fields;
        return false;
    }

    // Check if schema has changed
    if (fields.size() != current_schema_.size() ||
        !std::equal(fields.begin(), fields.end(), current_schema_.begin())) {

        // Schema has changed
        {
            std::lock_guard<std::mutex> stats_lock(stats_mutex_);
            stats_.schema_changes++;
        }

        // If auto-adapt is enabled, update the schema
        if (auto_adapt_schema_) {
            update_schema(fields);
        }

        return true;
    }

    return false;
}

void StreamParser::update_schema(const std::vector<std::string>& new_schema) {
    std::lock_guard<std::mutex> lock(schema_mutex_);
    current_schema_ = new_schema;

    // Notify schema change callback
    if (schema_change_callback_) {
        schema_change_callback_(new_schema);
    }

    // Update rule engine with new schema if available
    if (rule_engine_) {
        rule_engine_->update_schema(new_schema);
    }
}

} // namespace streaming
} // namespace csv