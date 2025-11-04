#ifndef STREAM_PARSER_H
#define STREAM_PARSER_H

#include "csv/core/csv_reader.h"
#include "csv/streaming/rule_engine.h"
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <memory>
#include <string>
#include <vector>
#include <functional>
#include <atomic>
#include <thread>
#include <queue>
#include <mutex>
#include <condition_variable>

namespace csv {
namespace streaming {

class StreamParser {
public:
    enum class StreamType {
        TCP,
        UDP,
        PIPE,
        FILE
    };

    struct StreamConfig {
        StreamType stream_type = StreamType::TCP;
        std::string host = "localhost";
        uint16_t port = 8080;
        std::string pipe_path = "/tmp/csv_stream";
        std::string file_path = "";
        size_t buffer_size = 65536;
        size_t max_queue_size = 1000;
        bool ssl_enabled = false;
        std::string ssl_cert_path = "";
        std::string ssl_key_path = "";
    };

    struct ParseResult {
        std::vector<std::string> fields;
        std::vector<std::string> errors;
        bool is_valid = true;
        uint64_t line_number = 0;
        uint64_t timestamp = 0;
    };

    using ParseCallback = std::function<void(const ParseResult&)>;
    using ErrorCallback = std::function<void(const std::string&, uint64_t)>;
    using SchemaChangeCallback = std::function<void(const std::vector<std::string>&)>;

    explicit StreamParser(const StreamConfig& config);
    ~StreamParser();

    StreamParser(const StreamParser&) = delete;
    StreamParser& operator=(const StreamParser&) = delete;

    // Start parsing the stream
    void start();

    // Stop parsing the stream
    void stop();

    // Set rule engine for validation
    void set_rule_engine(std::shared_ptr<RuleEngine> rule_engine);

    // Set callback for parsed records
    void set_parse_callback(ParseCallback callback);

    // Set callback for errors
    void set_error_callback(ErrorCallback callback);

    // Set callback for schema changes
    void set_schema_change_callback(SchemaChangeCallback callback);

    // Set whether to automatically adapt to schema changes
    void set_auto_adapt_schema(bool auto_adapt);

    // Get current schema
    std::vector<std::string> get_current_schema() const;

    // Get parse statistics
    struct Statistics {
        uint64_t total_lines = 0;
        uint64_t valid_lines = 0;
        uint64_t invalid_lines = 0;
        uint64_t schema_changes = 0;
        uint64_t bytes_processed = 0;
    };

    Statistics get_statistics() const;

private:
    void init_tcp_socket();
    void init_udp_socket();
    void init_pipe();
    void init_file();
    void init_ssl_context();

    void read_loop();
    void parse_loop();
    void process_buffer(const std::vector<char>& buffer);
    void process_line(const std::string& line, uint64_t line_number);
    bool detect_schema_change(const std::vector<std::string>& fields);
    void update_schema(const std::vector<std::string>& new_schema);

    StreamConfig config_;
    std::shared_ptr<RuleEngine> rule_engine_;
    ParseCallback parse_callback_;
    ErrorCallback error_callback_;
    SchemaChangeCallback schema_change_callback_;

    std::unique_ptr<boost::asio::io_context> io_context_;
    std::unique_ptr<boost::asio::ssl::context> ssl_context_;
    std::unique_ptr<boost::asio::ip::tcp::socket> tcp_socket_;
    std::unique_ptr<boost::asio::ip::udp::socket> udp_socket_;
    std::unique_ptr<boost::asio::posix::stream_descriptor> pipe_descriptor_;
    std::unique_ptr<std::ifstream> file_stream_;

    std::thread read_thread_;
    std::thread parse_thread_;
    std::atomic<bool> running_;
    std::atomic<bool> auto_adapt_schema_;

    std::queue<std::string> line_queue_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;

    std::vector<std::string> current_schema_;
    mutable std::mutex schema_mutex_;

    Statistics stats_;
    mutable std::mutex stats_mutex_;

    std::string partial_line_;
    mutable std::mutex partial_line_mutex_;

    uint64_t line_number_;
};

class StreamParserException : public std::runtime_error {
public:
    explicit StreamParserException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace streaming
} // namespace csv

#endif // STREAM_PARSER_H