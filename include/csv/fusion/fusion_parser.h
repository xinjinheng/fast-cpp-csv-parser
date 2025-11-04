#ifndef FUSION_PARSER_H
#define FUSION_PARSER_H

#include <csv/csv.h>
#include <csv/parser.hpp>
#include <csv/mapping/mapping_rules.h>
#include <csv/utility/string_utils.h>

#include <vector>
#include <map>
#include <string>
#include <memory>
#include <variant>
#include <optional>
#include <functional>

namespace csv {
namespace fusion {

// Forward declarations
class NestedFormatDetector;
class NestedFormatParser;
class FusionResultProcessor;

class FusionParser {
public:
    struct FusionOptions {
        // CSV parsing options
        csv::CSVFormat csv_format;
        
        // Fusion options
        bool enable_nested_format_detection = true;
        bool flatten_nested_structures = true;
        bool escape_subformat_delimiters = true;
        bool preserve_nested_hierarchy = false;
        std::string nested_field_prefix = "";
        std::string hierarchy_separator = ".";
        
        // Performance options
        size_t max_nested_depth = 5;
        size_t buffer_size = 65536;
        bool use_thread_pool = true;
        size_t thread_pool_size = std::thread::hardware_concurrency();
        
        // Output options
        bool include_source_field = false;
        std::string source_field_name = "_source_field";
        bool include_nested_depth = false;
        std::string depth_field_name = "_nested_depth";
    };

    struct NestedFieldInfo {
        size_t field_index;
        std::string field_name;
        std::string format_type; // "json", "xml", "csv", etc.
        size_t nested_depth;
        std::string original_value;
        std::variant<std::map<std::string, std::string>, std::vector<std::string>> parsed_value;
        std::vector<std::string> flattened_fields;
    };

    struct FusionResult {
        std::vector<std::string> headers;
        std::vector<std::vector<std::string>> rows;
        std::vector<NestedFieldInfo> nested_fields_info;
        size_t total_lines_processed;
        size_t total_nested_fields_detected;
        size_t total_nested_fields_parsed;
        double parsing_time_seconds;
        double throughput_mb_per_sec;
    };

    struct FormatDetectionResult {
        std::string format_type;
        double confidence_score;
        size_t start_position;
        size_t end_position;
        std::map<std::string, double> format_features;
    };

    struct ConflictResolutionResult {
        std::string escaped_value;
        std::vector<std::pair<char, char>> escaped_delimiters;
        bool success;
        std::string error_message;
    };

    FusionParser();
    explicit FusionParser(const FusionOptions& options);
    ~FusionParser();

    FusionParser(const FusionParser&) = delete;
    FusionParser& operator=(const FusionParser&) = delete;

    // Set fusion options
    void set_options(const FusionOptions& options);

    // Get current options
    FusionOptions get_options() const;

    // Parse a CSV file with nested formats
    FusionResult parse_file(const std::string& file_path);

    // Parse a CSV string with nested formats
    FusionResult parse_string(const std::string& csv_string);

    // Parse a CSV input stream with nested formats
    FusionResult parse_stream(std::istream& input_stream);

    // Register a custom nested format detector
    using CustomDetector = std::function<FormatDetectionResult(const std::string&)>;
    void register_custom_detector(const std::string& format_type, CustomDetector detector);

    // Register a custom nested format parser
    using CustomParser = std::function<std::variant<std::map<std::string, std::string>, std::vector<std::string>>(const std::string&)>;
    void register_custom_parser(const std::string& format_type, CustomParser parser);

    // Register a custom result processor
    using CustomProcessor = std::function<void(FusionResult&)>;
    void register_custom_processor(CustomProcessor processor);

    // Detect nested formats in a string
    std::vector<FormatDetectionResult> detect_nested_formats(const std::string& input) const;

    // Resolve delimiter conflicts between CSV and nested formats
    ConflictResolutionResult resolve_delimiter_conflict(const std::string& input, const std::string& format_type) const;

    // Flatten a nested structure into key-value pairs
    std::map<std::string, std::string> flatten_nested(const std::variant<std::map<std::string, std::string>, std::vector<std::string>>& nested, 
                                                    const std::string& prefix = "", size_t depth = 0) const;

    // Export fusion result to Parquet format
    bool export_to_parquet(const FusionResult& result, const std::string& output_path) const;

    // Export fusion result to ORC format
    bool export_to_orc(const FusionResult& result, const std::string& output_path) const;

    // Get supported nested formats
    static std::vector<std::string> get_supported_formats();

private:
    void initialize_default_detectors();
    void initialize_default_parsers();
    void initialize_default_processors();

    FusionResult process_csv_stream(std::istream& input_stream);
    std::vector<std::string> process_row(const std::vector<std::string>& row, std::vector<NestedFieldInfo>& nested_info);
    std::string process_field(const std::string& field, size_t field_index, const std::string& field_name, 
                            size_t row_index, NestedFieldInfo& nested_info);

    FusionOptions options_;
    std::unique_ptr<NestedFormatDetector> format_detector_;
    std::unique_ptr<NestedFormatParser> format_parser_;
    std::unique_ptr<FusionResultProcessor> result_processor_;

    std::map<std::string, CustomDetector> custom_detectors_;
    std::map<std::string, CustomParser> custom_parsers_;
    std::vector<CustomProcessor> custom_processors_;

    mutable std::mutex detectors_mutex_;
    mutable std::mutex parsers_mutex_;
    mutable std::mutex processors_mutex_;
};

class NestedFormatDetector {
public:
    NestedFormatDetector() = default;
    ~NestedFormatDetector() = default;

    // Detect nested formats in a string
    std::vector<FusionParser::FormatDetectionResult> detect(const std::string& input) const;

    // Register a custom detector
    void register_detector(const std::string& format_type, FusionParser::CustomDetector detector);

    // Remove a custom detector
    void remove_detector(const std::string& format_type);

    // Check if a format is supported
    bool is_format_supported(const std::string& format_type) const;

    // Get supported formats
    std::vector<std::string> get_supported_formats() const;

private:
    // Default detectors
    FusionParser::FormatDetectionResult detect_json(const std::string& input) const;
    FusionParser::FormatDetectionResult detect_xml(const std::string& input) const;
    FusionParser::FormatDetectionResult detect_csv(const std::string& input) const;
    FusionParser::FormatDetectionResult detect_yaml(const std::string& input) const;

    // Helper methods
    bool is_valid_json(const std::string& input) const;
    bool is_valid_xml(const std::string& input) const;
    bool is_valid_csv(const std::string& input) const;
    bool is_valid_yaml(const std::string& input) const;

    std::map<std::string, FusionParser::CustomDetector> detectors_;
    mutable std::mutex mutex_;
};

class NestedFormatParser {
public:
    NestedFormatParser() = default;
    ~NestedFormatParser() = default;

    // Parse a nested format string
    std::variant<std::map<std::string, std::string>, std::vector<std::string>> parse(
        const std::string& input, const std::string& format_type) const;

    // Register a custom parser
    void register_parser(const std::string& format_type, FusionParser::CustomParser parser);

    // Remove a custom parser
    void remove_parser(const std::string& format_type);

    // Check if a format is supported
    bool is_format_supported(const std::string& format_type) const;

    // Get supported formats
    std::vector<std::string> get_supported_formats() const;

private:
    // Default parsers
    std::map<std::string, std::string> parse_json(const std::string& input) const;
    std::map<std::string, std::string> parse_xml(const std::string& input) const;
    std::vector<std::string> parse_csv(const std::string& input) const;
    std::map<std::string, std::string> parse_yaml(const std::string& input) const;

    std::map<std::string, FusionParser::CustomParser> parsers_;
    mutable std::mutex mutex_;
};

class FusionResultProcessor {
public:
    FusionResultProcessor() = default;
    ~FusionResultProcessor() = default;

    // Process fusion result
    void process(FusionResult& result) const;

    // Register a custom processor
    void register_processor(FusionParser::CustomProcessor processor);

    // Remove a custom processor
    void remove_processor(size_t index);

    // Clear all custom processors
    void clear_processors();

private:
    // Default processors
    void flatten_result(FusionResult& result) const;
    void add_metadata(FusionResult& result) const;
    void optimize_memory(FusionResult& result) const;

    std::vector<FusionParser::CustomProcessor> processors_;
    mutable std::mutex mutex_;
};

class FusionException : public std::runtime_error {
public:
    explicit FusionException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace fusion
} // namespace csv

#endif // FUSION_PARSER_H