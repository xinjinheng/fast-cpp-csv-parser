#include <iostream>
#include <vector>
#include <string>
#include <chrono>
#include <thread>
#include <memory>
#include <unordered_map>
#include <numeric>
#include <algorithm>
#include <random>

// Include all the necessary headers from our library
#include <csv/csv.h>
#include <csv/distributed/distributed_parser_coordinator.h>
#include <csv/mapping/type_info.h>
#include <csv/mapping/mapping_rules.h>
#include <csv/streaming/stream_parser.h>
#include <csv/streaming/rule_engine.h>
#include <csv/streaming/websocket_server.h>
#include <csv/ml/learning_engine.h>
#include <csv/fusion/fusion_parser.h>

using namespace csv;
using namespace csv::distributed;
using namespace csv::mapping;
using namespace csv::streaming;
using namespace csv::ml;
using namespace csv::fusion;

// Define a sample struct for testing the mapping engine
struct UserData {
    int id;
    std::string name;
    std::string email;
    int age;
    double salary;
    std::string created_at;
    std::vector<std::string> tags;
    std::unordered_map<std::string, std::string> metadata;
    bool active;
};

// Define a nested struct for testing complex mapping
struct OrderData {
    int order_id;
    int user_id;
    double total_amount;
    std::string order_date;
    std::vector<std::pair<std::string, int>> items;
    UserData user_info;
};

// Generate sample CSV data for testing
std::string generate_sample_csv(int rows = 1000) {
    std::ostringstream oss;
    oss << "id,name,email,age,salary,created_at,tags,metadata,active\n";
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> age_dist(18, 65);
    std::uniform_real_distribution<> salary_dist(30000, 150000);
    std::uniform_int_distribution<> active_dist(0, 1);
    
    for (int i = 0; i < rows; ++i) {
        oss << i << ",";
        oss << "User_" << i << ",";
        oss << "user" << i << "@example.com,";
        oss << age_dist(gen) << ",";
        oss << std::fixed << std::setprecision(2) << salary_dist(gen) << ",";
        oss << "2023-01-01T12:00:00Z,";
        oss << "tag1,tag2,tag3,";
        oss << R"({"role": "user", "status": "active"})" << ",";
        oss << active_dist(gen) << "\n";
    }
    
    return oss.str();
}

// Generate sample CSV with nested JSON for testing fusion parser
std::string generate_fusion_csv(int rows = 100) {
    std::ostringstream oss;
    oss << "order_id,user_id,order_date,items,user_info,total_amount\n";
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_real_distribution<> amount_dist(10, 1000);
    
    for (int i = 0; i < rows; ++i) {
        oss << i << ",";
        oss << (i % 100) << ",";
        oss << "2023-01-01T12:00:00Z,";
        oss << R"([{"name": "item1", "quantity": 2}, {"name": "item2", "quantity": 1}])" << ",";
        oss << R"({"id": )" << (i % 100) << R"(, "name": "User_" << )" << (i % 100) << R"(, "email": "user" << )" << (i % 100) << R"(@example.com})" << ",";
        oss << std::fixed << std::setprecision(2) << amount_dist(gen) << "\n";
    }
    
    return oss.str();
}

// Test 1: Distributed CSV Parser
void test_distributed_parser() {
    std::cout << "=== Test 1: Distributed CSV Parser ===\n";
    
    try {
        // Create a distributed parser coordinator
        DistributedParserCoordinator coordinator("127.0.0.1", 5555);
        
        // Start the coordinator
        coordinator.start();
        
        // Create a job configuration
        DistributedParserCoordinator::JobConfig config;
        config.input_file = "sample_large.csv"; // This would be a real large file in production
        config.chunk_size_mb = 100;
        config.delimiter = ',';
        config.has_header = true;
        
        // Add some aggregation operations
        config.aggregation_operations.push_back({
            "sum_salary",
            AggregationOperation::OperationType::SUM,
            5 // salary column index
        });
        
        config.aggregation_operations.push_back({
            "avg_age",
            AggregationOperation::OperationType::AVG,
            3 // age column index
        });
        
        config.aggregation_operations.push_back({
            "count_users",
            AggregationOperation::OperationType::COUNT,
            0 // id column index
        });
        
        // Create and start the job
        auto job_id = coordinator.create_job(config);
        std::cout << "Created distributed job with ID: " << job_id << std::endl;
        
        coordinator.start_job(job_id);
        
        // Monitor job progress
        for (int i = 0; i < 10; ++i) {
            auto progress = coordinator.get_job_progress(job_id);
            std::cout << "Job progress: " << (progress.completed_chunks * 100.0 / progress.total_chunks) << "%" << std::endl;
            
            if (progress.status == JobProgress::JobStatus::COMPLETED) {
                break;
            }
            
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        
        // Get results
        auto results = coordinator.get_aggregation_results(job_id);
        std::cout << "Aggregation Results:\n";
        for (const auto& [name, value] : results) {
            std::cout << name << ": " << value << std::endl;
        }
        
        // Stop the coordinator
        coordinator.stop();
        
        std::cout << "✓ Distributed parser test completed\n\n";
        
    } catch (const DistributedParserException& e) {
        std::cerr << "✗ Distributed parser error: " << e.what() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "✗ Unexpected error: " << e.what() << std::endl;
    }
}

// Test 2: CSV Mapping Engine
void test_mapping_engine() {
    std::cout << "=== Test 2: CSV Mapping Engine ===\n";
    
    try {
        // Generate sample CSV data
        auto csv_data = generate_sample_csv(100);
        
        // Create CSV reader
        CSVReader reader(csv_data);
        
        // Create mapping rules for UserData struct
        MappingRules rules;
        rules.add_field_mapping("id", offsetof(UserData, id), TypeInfo::create<int>());
        rules.add_field_mapping("name", offsetof(UserData, name), TypeInfo::create<std::string>());
        rules.add_field_mapping("email", offsetof(UserData, email), TypeInfo::create<std::string>());
        rules.add_field_mapping("age", offsetof(UserData, age), TypeInfo::create<int>());
        rules.add_field_mapping("salary", offsetof(UserData, salary), TypeInfo::create<double>());
        rules.add_field_mapping("created_at", offsetof(UserData, created_at), TypeInfo::create<std::string>());
        rules.add_field_mapping("tags", offsetof(UserData, tags), TypeInfo::create<std::vector<std::string>>());
        rules.add_field_mapping("metadata", offsetof(UserData, metadata), TypeInfo::create<std::unordered_map<std::string, std::string>>());
        rules.add_field_mapping("active", offsetof(UserData, active), TypeInfo::create<bool>());
        
        // Set conversion options
        rules.set_conversion_options({
            true, // enable type deduction
            true, // enable base64 encoding for binary
            true, // enable ISO8601 datetime parsing
            false // disable circular reference detection (not needed here)
        });
        
        // Create deserializer
        CSVDeserializer deserializer(rules);
        
        // Deserialize CSV to UserData objects
        std::vector<UserData> users;
        users.reserve(100);
        
        for (auto&& row : reader) {
            UserData user;
            deserializer.deserialize_row(row, &user);
            users.push_back(std::move(user));
        }
        
        std::cout << "Deserialized " << users.size() << " UserData objects\n";
        
        // Test serialization back to CSV
        CSVSerializer serializer(rules);
        
        std::ostringstream oss;
        serializer.serialize_header(oss);
        
        for (const auto& user : users) {
            serializer.serialize_object(user, oss);
        }
        
        std::cout << "Serialized back to CSV (" << oss.str().size() << " bytes)\n";
        
        // Test type deduction
        std::cout << "Testing type deduction...\n";
        
        std::vector<std::string> test_values = {
            "true", "false", // booleans
            "123", "-456", "7890123", // integers
            "3.14", "-2.718", "1e10", "1.23e-4", // floats
            "2023-01-01T12:00:00Z", "2023-12-31", // datetime
            "SGVsbG8gV29ybGQ=", // base64
            "hello world" // string
        };
        
        TypeDeducer deducer;
        for (const auto& value : test_values) {
            auto type = deducer.deduce_type(value);
            std::cout << "Value: '" << value << "' -> Type: " << FieldTypeToString(type) << std::endl;
        }
        
        std::cout << "✓ Mapping engine test completed\n\n";
        
    } catch (const TypeInfoException& e) {
        std::cerr << "✗ Type info error: " << e.what() << std::endl;
    } catch (const MappingException& e) {
        std::cerr << "✗ Mapping error: " << e.what() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "✗ Unexpected error: " << e.what() << std::endl;
    }
}

// Test 3: Real-time Stream Parser and Rule Engine
void test_stream_parser_and_rule_engine() {
    std::cout << "=== Test 3: Real-time Stream Parser and Rule Engine ===\n";
    
    try {
        // Create stream parser configuration
        StreamParser::StreamConfig config;
        config.stream_type = StreamParser::StreamType::FILE_STREAM;
        config.source = "sample_stream.csv"; // This would be a real stream source in production
        config.delimiter = ',';
        config.has_header = true;
        config.buffer_size = 65536;
        config.max_lines_per_batch = 100;
        config.auto_detect_schema = true;
        config.enable_async = true;
        config.thread_pool_size = 4;
        config.max_pending_batches = 10;
        config.preserve_quotes = false;
        config.skip_empty_lines = true;
        config.comment_char = '#';
        config.schema_evolution_strategy = StreamParser::SchemaEvolutionStrategy::MERGE;
        config.backoff_strategy = StreamParser::BackoffStrategy::EXPONENTIAL;
        config.max_retries = 3;
        config.retry_delay_ms = 1000;
        config.websocket_url = "ws://localhost:8080";
        config.websocket_buffer_size = 16384;
        config.websocket_reconnect_interval = 5000;
        config.websocket_max_reconnect_attempts = 5;
        config.websocket_ping_interval = 30000;
        config.websocket_pong_timeout = 10000;
        
        // Create stream parser
        StreamParser parser(config);
        
        // Create rule engine
        RuleEngine rule_engine;
        
        // Add validation rules
        rule_engine.add_validation_rule({
            "email_format",
            RuleType::REGEX,
            "email",
            R"(^[a-zA-Z0-9._%+-]+@[a-zA-Z0-9.-]+\.[a-zA-Z]{2,}$)",
            "Invalid email format",
            1.0, // severity
            false // not mandatory
        });
        
        rule_engine.add_validation_rule({
            "age_range",
            RuleType::RANGE,
            "age",
            "18,65",
            "Age must be between 18 and 65",
            1.0,
            true // mandatory
        });
        
        rule_engine.add_validation_rule({
            "salary_positive",
            RuleType::CUSTOM,
            "salary",
            "value > 0",
            "Salary must be positive",
            1.0,
            true
        });
        
        rule_engine.add_validation_rule({
            "active_flag",
            RuleType::TYPE_CHECK,
            "active",
            "boolean",
            "Active flag must be a boolean value",
            0.5,
            true
        });
        
        // Add transformation rules
        rule_engine.add_transformation_rule({
            "uppercase_name",
            RuleType::TRANSFORMATION,
            "name",
            "uppercase",
            "Convert name to uppercase",
            1.0
        });
        
        // Set callback for parsed data
        parser.set_data_callback([&rule_engine](const CSVRow& row, const std::vector<std::string>& headers, const StreamParser::StreamStats& stats) {
            // Validate the row
            auto validation_result = rule_engine.validate_record(row);
            
            if (validation_result.is_valid) {
                // Apply transformations
                auto transformed_row = rule_engine.apply_transformations(row);
                
                // Process the valid row (in production, this would be sent to downstream systems)
            } else {
                // Handle invalid row (in production, this would be sent to an error queue)
                std::cerr << "Invalid row: " << validation_result.error_message << std::endl;
            }
        });
        
        // Set callback for schema changes
        parser.set_schema_change_callback([&rule_engine](const std::vector<std::string>& new_headers, const std::vector<FieldType>& new_types) {
            std::cout << "Schema changed! New headers: " << csv::utility::join(new_headers, ",") << std::endl;
            
            // Update rule engine with new schema
            rule_engine.update_schema(new_headers, new_types);
        });
        
        // Set callback for errors
        parser.set_error_callback([](const std::string& error, StreamParser::ErrorType type) {
            std::cerr << "Stream error (type " << static_cast<int>(type) << "): " << error << std::endl;
        });
        
        // Set callback for stats
        parser.set_stats_callback([](const StreamParser::StreamStats& stats) {
            std::cout << "Stream stats: lines_processed=" << stats.lines_processed 
                      << ", valid_lines=" << stats.valid_lines 
                      << ", invalid_lines=" << stats.invalid_lines 
                      << ", throughput=" << stats.throughput_mb_per_sec << "MB/s" << std::endl;
        });
        
        // Start the parser
        parser.start();
        
        // Run for a short time to simulate real-time processing
        std::this_thread::sleep_for(std::chrono::seconds(5));
        
        // Stop the parser
        parser.stop();
        
        std::cout << "✓ Stream parser and rule engine test completed\n\n";
        
    } catch (const StreamParserException& e) {
        std::cerr << "✗ Stream parser error: " << e.what() << std::endl;
    } catch (const RuleEngineException& e) {
        std::cerr << "✗ Rule engine error: " << e.what() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "✗ Unexpected error: " << e.what() << std::endl;
    }
}

// Test 4: Cross-format Data Fusion Parser
void test_fusion_parser() {
    std::cout << "=== Test 4: Cross-format Data Fusion Parser ===\n";
    
    try {
        // Generate sample CSV with nested JSON
        auto fusion_csv = generate_fusion_csv(10);
        
        // Create fusion parser options
        FusionParser::FusionOptions options;
        options.enable_nested_format_detection = true;
        options.flatten_nested_structures = true;
        options.max_nested_depth = 3;
        options.hierarchy_separator = ".";
        options.nested_field_prefix = "nested";
        options.escape_subformat_delimiters = true;
        options.csv_format = CSVFormat().delimiter(',').quote('"').header();
        options.use_thread_pool = true;
        options.thread_pool_size = 4;
        
        // Create fusion parser
        FusionParser fusion_parser(options);
        
        // Parse the CSV with nested JSON
        auto result = fusion_parser.parse_string(fusion_csv);
        
        std::cout << "Fusion parser results:\n";
        std::cout << "  Lines processed: " << result.total_lines_processed << std::endl;
        std::cout << "  Nested fields detected: " << result.total_nested_fields_detected << std::endl;
        std::cout << "  Nested fields parsed: " << result.total_nested_fields_parsed << std::endl;
        std::cout << "  Parsing time: " << std::fixed << std::setprecision(2) << result.parsing_time_seconds << "s" << std::endl;
        std::cout << "  Throughput: " << std::fixed << std::setprecision(2) << result.throughput_mb_per_sec << "MB/s" << std::endl;
        
        // Show sample of parsed data
        if (!result.rows.empty() && !result.headers.empty()) {
            std::cout << "\nSample headers:\n  " << csv::utility::join(result.headers, ", ") << std::endl;
            
            std::cout << "\nSample row:\n  " << csv::utility::join(result.rows[0], ", ") << std::endl;
        }
        
        // Test exporting to Parquet (commented out for now)
        // std::cout << "\nExporting to Parquet...\n";
        // if (fusion_parser.export_to_parquet(result, "fusion_result.parquet")) {
        //     std::cout << "✓ Successfully exported to Parquet" << std::endl;
        // } else {
        //     std::cout << "✗ Failed to export to Parquet" << std::endl;
        // }
        
        std::cout << "✓ Fusion parser test completed\n\n";
        
    } catch (const FusionException& e) {
        std::cerr << "✗ Fusion parser error: " << e.what() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "✗ Unexpected error: " << e.what() << std::endl;
    }
}

// Test 5: Machine Learning-based Smart Parser
void test_learning_engine() {
    std::cout << "=== Test 5: Machine Learning-based Smart Parser ===\n";
    
    try {
        // Create learning engine
        LearningEngine learning_engine;
        
        // Initialize with default parameters
        learning_engine.initialize();
        
        // Create a sample parse task info
        LearningEngine::ParseTaskInfo task_info;
        task_info.file_path = "sample_large.csv";
        task_info.file_size_mb = 1024; // 1GB
        task_info.field_count = 9;
        task_info.row_count = 1000000;
        task_info.delimiter = ',';
        task_info.has_header = true;
        task_info.quote_char = '"';
        
        // Simulate parsing features
        task_info.field_types = {
            "integer", "string", "string", "integer", "float", 
            "datetime", "array", "map", "boolean"
        };
        
        task_info.field_statistics = {
            {"id", {1000000, 0, 999999, 0.0, 0.0, 0, false}}, // integer
            {"name", {1000000, 0, 0, 0.0, 0.0, 8, true}}, // string
            {"email", {1000000, 0, 0, 0.0, 0.0, 25, true}}, // string
            {"age", {1000000, 18, 65, 41.5, 12.3, 0, false}}, // integer
            {"salary", {1000000, 30000.0, 150000.0, 85000.0, 25000.0, 0, false}}, // float
            {"created_at", {1000000, 0, 0, 0.0, 0.0, 20, true}}, // datetime
            {"tags", {1000000, 0, 0, 0.0, 0.0, 15, true}}, // array
            {"metadata", {1000000, 0, 0, 0.0, 0.0, 50, true}}, // map
            {"active", {1000000, 0, 1, 0.75, 0.433, 0, false}} // boolean
        };
        
        task_info.parse_options = {
            65536, // buffer_size
            4, // thread_count
            true, // use_async_io
            true, // enable_sse
            true, // enable_avx
            "jemalloc", // memory_allocator
            true, // enable_compression
            "snappy", // compression_algorithm
            100, // chunk_size_mb
            "crc32", // checksum_algorithm
            true // enable_bloom_filter
        };
        
        task_info.performance_metrics = {
            125.5, // parsing_time_seconds
            8.0, // throughput_mb_per_sec
            0.001, // error_rate
            4096.0, // memory_usage_mb
            50.0, // cpu_usage_percent
            10.0 // io_usage_percent
        };
        
        // Record the parse task
        learning_engine.record_parse_task(task_info);
        
        // Get optimized parameters for a similar file
        auto optimized_params = learning_engine.get_optimized_parameters(task_info);
        
        std::cout << "Optimized parsing parameters:\n";
        std::cout << "  Buffer size: " << optimized_params.buffer_size << " bytes" << std::endl;
        std::cout << "  Thread count: " << optimized_params.thread_count << std::endl;
        std::cout << "  Use async I/O: " << (optimized_params.use_async_io ? "Yes" : "No") << std::endl;
        std::cout << "  Enable SSE: " << (optimized_params.enable_sse ? "Yes" : "No") << std::endl;
        std::cout << "  Enable AVX: " << (optimized_params.enable_avx ? "Yes" : "No") << std::endl;
        std::cout << "  Memory allocator: " << optimized_params.memory_allocator << std::endl;
        std::cout << "  Chunk size: " << optimized_params.chunk_size_mb << " MB" << std::endl;
        
        // Get performance analysis report
        auto analysis_report = learning_engine.analyze_performance(task_info);
        
        std::cout << "\nPerformance analysis report:\n";
        std::cout << "  Overall performance: " << analysis_report.overall_performance << "/10" << std::endl;
        std::cout << "  Bottlenecks: " << csv::utility::join(analysis_report.bottlenecks, ", ") << std::endl;
        std::cout << "  Optimization suggestions: " << analysis_report.optimization_suggestions.size() << " suggestions" << std::endl;
        
        for (size_t i = 0; i < analysis_report.optimization_suggestions.size(); ++i) {
            std::cout << "    " << (i + 1) << ". " << analysis_report.optimization_suggestions[i] << std::endl;
        }
        
        // Get code optimization recommendations
        auto code_recommendations = learning_engine.get_code_optimization_recommendations();
        
        std::cout << "\nCode optimization recommendations: " << code_recommendations.size() << " recommendations" << std::endl;
        for (size_t i = 0; i < code_recommendations.size(); ++i) {
            std::cout << "    " << (i + 1) << ". " << code_recommendations[i] << std::endl;
        }
        
        // Save the learning model
        learning_engine.save_model("learning_model.tflite");
        std::cout << "✓ Learning engine model saved\n";
        
        std::cout << "✓ Learning engine test completed\n\n";
        
    } catch (const LearningException& e) {
        std::cerr << "✗ Learning engine error: " << e.what() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "✗ Unexpected error: " << e.what() << std::endl;
    }
}

// Test 6: WebSocket Server for Real-time Monitoring
void test_websocket_server() {
    std::cout << "=== Test 6: WebSocket Server for Real-time Monitoring ===\n";
    
    try {
        // Create WebSocket server configuration
        WebSocketServer::Config config;
        config.address = "0.0.0.0";
        config.port = 8080;
        config.thread_pool_size = 4;
        config.max_connections = 100;
        config.max_message_size = 16384;
        config.timeout_seconds = 30;
        config.ping_interval_seconds = 10;
        config.enable_compression = true;
        config.compression_level = 5;
        config.enable_tls = false;
        
        // Create WebSocket server
        WebSocketServer server(config);
        
        // Set connection callback
        server.set_on_connect([](const WebSocketServer::SessionId& session_id) {
            std::cout << "WebSocket client connected: " << session_id << std::endl;
        });
        
        // Set disconnection callback
        server.set_on_disconnect([](const WebSocketServer::SessionId& session_id, const std::string& reason) {
            std::cout << "WebSocket client disconnected: " << session_id << " (" << reason << ")" << std::endl;
        });
        
        // Set message callback
        server.set_on_message([&server](const WebSocketServer::SessionId& session_id, const std::string& message) {
            std::cout << "Received message from " << session_id << ": " << message << std::endl;
            
            // Echo the message back
            server.send_message(session_id, "Echo: " + message);
        });
        
        // Set error callback
        server.set_on_error([](const std::string& error) {
            std::cerr << "WebSocket server error: " << error << std::endl;
        });
        
        // Start the server in a separate thread
        std::thread server_thread([&server]() {
            server.start();
        });
        
        // Give server time to start
        std::this_thread::sleep_for(std::chrono::seconds(2));
        
        // Simulate sending monitoring data
        std::thread monitoring_thread([&server]() {
            for (int i = 0; i < 5; ++i) {
                // Create sample monitoring data
                nlohmann::json monitor_data;
                monitor_data["timestamp"] = std::chrono::system_clock::now().time_since_epoch().count();
                monitor_data["system_stats"]["cpu_usage"] = 45.5;
                monitor_data["system_stats"]["memory_usage"] = 68.2;
                monitor_data["system_stats"]["disk_io"] = 12.3;
                monitor_data["parse_stats"]["lines_processed"] = 100000 + i * 1000;
                monitor_data["parse_stats"]["valid_lines"] = 99500 + i * 995;
                monitor_data["parse_stats"]["invalid_lines"] = 500 + i * 5;
                monitor_data["parse_stats"]["throughput"] = 8.5 + (i % 3) * 0.5;
                
                // Broadcast to all clients
                server.broadcast_message(monitor_data.dump());
                
                std::this_thread::sleep_for(std::chrono::seconds(1));
            }
        });
        
        // Run for a short time
        std::this_thread::sleep_for(std::chrono::seconds(5));
        
        // Stop the server
        server.stop();
        
        if (server_thread.joinable()) {
            server_thread.join();
        }
        
        if (monitoring_thread.joinable()) {
            monitoring_thread.join();
        }
        
        std::cout << "✓ WebSocket server test completed\n\n";
        
    } catch (const std::exception& e) {
        std::cerr << "✗ Unexpected error: " << e.what() << std::endl;
    }
}

int main() {
    std::cout << "=========================================" << std::endl;
    std::cout << "Fast C++ CSV Parser - All Modules Example" << std::endl;
    std::cout << "=========================================\n\n";
    
    // Run all tests
    test_distributed_parser();
    test_mapping_engine();
    test_stream_parser_and_rule_engine();
    test_fusion_parser();
    test_learning_engine();
    test_websocket_server();
    
    std::cout << "=========================================" << std::endl;
    std::cout << "All tests completed!" << std::endl;
    std::cout << "=========================================" << std::endl;
    
    return 0;
}