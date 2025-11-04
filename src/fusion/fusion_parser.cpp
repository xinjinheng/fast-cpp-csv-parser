#include <csv/fusion/fusion_parser.h>
#include <csv/csv.h>
#include <csv/parser.hpp>
#include <csv/utility/string_utils.h>
#include <csv/utility/file_utils.h>

// Third-party libraries
#include <nlohmann/json.hpp>
#include <pugixml.hpp>
#include <yaml-cpp/yaml.h>
#include <arrow/api.h>
#include <arrow/csv/api.h>
#include <arrow/io/api.h>
#include <parquet/arrow/writer.h>
#include <orc/arrow/writer.h>

#include <fstream>
#include <sstream>
#include <thread>
#include <future>
#include <algorithm>
#include <regex>
#include <queue>
#include <numeric>

namespace csv {
namespace fusion {

using json = nlohmann::json;

// FusionParser implementation
FusionParser::FusionParser()
    : format_detector_(std::make_unique<NestedFormatDetector>()),
      format_parser_(std::make_unique<NestedFormatParser>()),
      result_processor_(std::make_unique<FusionResultProcessor>()) {
    initialize_default_detectors();
    initialize_default_parsers();
    initialize_default_processors();
}

FusionParser::FusionParser(const FusionOptions& options)
    : options_(options),
      format_detector_(std::make_unique<NestedFormatDetector>()),
      format_parser_(std::make_unique<NestedFormatParser>()),
      result_processor_(std::make_unique<FusionResultProcessor>()) {
    initialize_default_detectors();
    initialize_default_parsers();
    initialize_default_processors();
}

FusionParser::~FusionParser() = default;

void FusionParser::set_options(const FusionOptions& options) {
    options_ = options;
}

FusionParser::FusionOptions FusionParser::get_options() const {
    return options_;
}

FusionParser::FusionResult FusionParser::parse_file(const std::string& file_path) {
    if (!csv::utility::file_exists(file_path)) {
        throw FusionException("File not found: " + file_path);
    }
    
    std::ifstream file(file_path, std::ios::binary);
    if (!file) {
        throw FusionException("Failed to open file: " + file_path);
    }
    
    return parse_stream(file);
}

FusionParser::FusionResult FusionParser::parse_string(const std::string& csv_string) {
    std::istringstream stream(csv_string);
    return parse_stream(stream);
}

FusionParser::FusionResult FusionParser::parse_stream(std::istream& input_stream) {
    auto start_time = std::chrono::high_resolution_clock::now();
    
    FusionResult result;
    
    // Process CSV stream
    result = process_csv_stream(input_stream);
    
    // Apply custom processors
    {
        std::lock_guard<std::mutex> lock(processors_mutex_);
        for (auto& processor : custom_processors_) {
            processor(result);
        }
    }
    
    // Apply default result processing
    result_processor_->process(result);
    
    // Calculate performance metrics
    auto end_time = std::chrono::high_resolution_clock::now();
    result.parsing_time_seconds = std::chrono::duration<double>(end_time - start_time).count();
    
    // Calculate throughput (approximate)
    input_stream.seekg(0, std::ios::end);
    size_t file_size = input_stream.tellg();
    input_stream.seekg(0, std::ios::beg);
    
    if (result.parsing_time_seconds > 0) {
        result.throughput_mb_per_sec = (file_size / (1024 * 1024)) / result.parsing_time_seconds;
    }
    
    return result;
}

void FusionParser::register_custom_detector(const std::string& format_type, CustomDetector detector) {
    std::lock_guard<std::mutex> lock(detectors_mutex_);
    custom_detectors_[format_type] = std::move(detector);
    format_detector_->register_detector(format_type, custom_detectors_[format_type]);
}

void FusionParser::register_custom_parser(const std::string& format_type, CustomParser parser) {
    std::lock_guard<std::mutex> lock(parsers_mutex_);
    custom_parsers_[format_type] = std::move(parser);
    format_parser_->register_parser(format_type, custom_parsers_[format_type]);
}

void FusionParser::register_custom_processor(CustomProcessor processor) {
    std::lock_guard<std::mutex> lock(processors_mutex_);
    custom_processors_.push_back(std::move(processor));
}

std::vector<FusionParser::FormatDetectionResult> FusionParser::detect_nested_formats(const std::string& input) const {
    return format_detector_->detect(input);
}

FusionParser::ConflictResolutionResult FusionParser::resolve_delimiter_conflict(const std::string& input, const std::string& format_type) const {
    ConflictResolutionResult result;
    
    if (!options_.escape_subformat_delimiters) {
        result.escaped_value = input;
        result.success = true;
        return result;
    }
    
    // Get CSV delimiter
    char csv_delimiter = options_.csv_format.get_delimiter();
    
    // For JSON, we need to escape CSV delimiters inside strings
    if (format_type == "json") {
        std::string escaped = input;
        std::vector<std::pair<char, char>> escaped_chars;
        
        // Find all CSV delimiters inside JSON strings
        bool in_string = false;
        char string_delimiter = '"';
        
        for (size_t i = 0; i < escaped.size(); ++i) {
            char c = escaped[i];
            
            // Handle escaped quotes
            if (c == '\\' && i + 1 < escaped.size() && escaped[i + 1] == string_delimiter) {
                i++; // Skip escaped quote
                continue;
            }
            
            // Handle string delimiters
            if (c == string_delimiter) {
                in_string = !in_string;
                continue;
            }
            
            // Escape CSV delimiter inside string
            if (in_string && c == csv_delimiter) {
                escaped.replace(i, 1, "\\\\" + std::string(1, csv_delimiter));
                escaped_chars.emplace_back(csv_delimiter, '\\');
                i++; // Skip the escaped character
            }
        }
        
        result.escaped_value = escaped;
        result.escaped_delimiters = std::move(escaped_chars);
        result.success = true;
        return result;
    }
    
    // For XML, we need to escape CSV delimiters inside text nodes
    if (format_type == "xml") {
        std::string escaped = input;
        std::vector<std::pair<char, char>> escaped_chars;
        
        // Simple XML parsing to find text nodes
        bool in_tag = false;
        bool in_text = false;
        
        for (size_t i = 0; i < escaped.size(); ++i) {
            char c = escaped[i];
            
            if (c == '<') {
                in_tag = true;
                in_text = false;
            } else if (c == '>') {
                in_tag = false;
                in_text = true;
            }
            
            if (in_text && !in_tag && c == csv_delimiter) {
                escaped.replace(i, 1, "\\\\" + std::string(1, csv_delimiter));
                escaped_chars.emplace_back(csv_delimiter, '\\');
                i++; // Skip the escaped character
            }
        }
        
        result.escaped_value = escaped;
        result.escaped_delimiters = std::move(escaped_chars);
        result.success = true;
        return result;
    }
    
    // For other formats, just escape all CSV delimiters
    std::string escaped = input;
    std::vector<std::pair<char, char>> escaped_chars;
    
    size_t pos = 0;
    while ((pos = escaped.find(csv_delimiter, pos)) != std::string::npos) {
        escaped.replace(pos, 1, "\\\\" + std::string(1, csv_delimiter));
        escaped_chars.emplace_back(csv_delimiter, '\\');
        pos += 2; // Skip the escaped character
    }
    
    result.escaped_value = escaped;
    result.escaped_delimiters = std::move(escaped_chars);
    result.success = true;
    
    return result;
}

std::map<std::string, std::string> FusionParser::flatten_nested(
    const std::variant<std::map<std::string, std::string>, std::vector<std::string>>& nested, 
    const std::string& prefix, size_t depth) const {
    
    std::map<std::string, std::string> flattened;
    
    if (depth > options_.max_nested_depth) {
        return flattened; // Stop at maximum depth
    }
    
    if (std::holds_alternative<std::map<std::string, std::string>>(nested)) {
        const auto& map = std::get<std::map<std::string, std::string>>(nested);
        
        for (const auto& [key, value] : map) {
            std::string new_prefix = prefix.empty() ? key : prefix + options_.hierarchy_separator + key;
            flattened[new_prefix] = value;
        }
    } else if (std::holds_alternative<std::vector<std::string>>(nested)) {
        const auto& vec = std::get<std::vector<std::string>>(nested);
        
        for (size_t i = 0; i < vec.size(); ++i) {
            std::string new_prefix = prefix.empty() ? std::to_string(i) : prefix + options_.hierarchy_separator + std::to_string(i);
            flattened[new_prefix] = vec[i];
        }
    }
    
    return flattened;
}

bool FusionParser::export_to_parquet(const FusionResult& result, const std::string& output_path) const {
    try {
        // Create Arrow schema
        auto schema = arrow::schema({});
        
        // Create Arrow table
        std::shared_ptr<arrow::Table> table;
        
        // Write to Parquet file
        auto output = arrow::io::FileOutputStream::Open(output_path).ValueOrDie();
        parquet::WriterProperties::Builder builder;
        builder.compression(arrow::Compression::SNAPPY);
        auto writer_properties = builder.build();
        
        auto status = parquet::arrow::WriteTable(*table, arrow::default_memory_pool(), output, 
                                               65536, writer_properties);
        
        return status.ok();
    } catch (const std::exception& e) {
        return false;
    }
}

bool FusionParser::export_to_orc(const FusionResult& result, const std::string& output_path) const {
    try {
        // Create Arrow schema
        auto schema = arrow::schema({});
        
        // Create Arrow table
        std::shared_ptr<arrow::Table> table;
        
        // Write to ORC file
        auto output = arrow::io::FileOutputStream::Open(output_path).ValueOrDie();
        orc::WriterOptions writer_options;
        writer_options.compression = orc::CompressionKind::SNAPPY;
        
        auto status = orc::arrow::WriteTable(*table, arrow::default_memory_pool(), output, 
                                           65536, writer_options);
        
        return status.ok();
    } catch (const std::exception& e) {
        return false;
    }
}

std::vector<std::string> FusionParser::get_supported_formats() {
    return {"json", "xml", "csv", "yaml"};
}

void FusionParser::initialize_default_detectors() {
    // Default detectors are already registered in NestedFormatDetector constructor
}

void FusionParser::initialize_default_parsers() {
    // Default parsers are already registered in NestedFormatParser constructor
}

void FusionParser::initialize_default_processors() {
    // Default processors are already registered in FusionResultProcessor constructor
}

FusionParser::FusionResult FusionParser::process_csv_stream(std::istream& input_stream) {
    FusionResult result;
    
    // Create CSV reader
    csv::CSVReader reader(input_stream, options_.csv_format);
    
    // Get headers
    result.headers = reader.get_headers();
    
    // Process rows
    size_t row_index = 0;
    
    if (options_.use_thread_pool && options_.thread_pool_size > 1) {
        // Use thread pool for parallel processing
        std::vector<std::future<std::vector<std::string>>> futures;
        std::queue<std::vector<std::string>> row_queue;
        std::mutex queue_mutex;
        std::condition_variable queue_cv;
        bool done = false;
        
        // Start worker threads
        for (size_t i = 0; i < options_.thread_pool_size; ++i) {
            futures.emplace_back(std::async(std::launch::async, [&]() {
                std::vector<std::string> processed_rows;
                
                while (true) {
                    std::vector<std::string> row;
                    
                    {   
                        std::unique_lock<std::mutex> lock(queue_mutex);
                        queue_cv.wait(lock, [&]() { return done || !row_queue.empty(); });
                        
                        if (done && row_queue.empty()) {
                            break;
                        }
                        
                        row = std::move(row_queue.front());
                        row_queue.pop();
                    }
                    
                    // Process row
                    std::vector<NestedFieldInfo> row_nested_info;
                    std::vector<std::string> processed_row = process_row(row, row_nested_info);
                    
                    // Add to results
                    processed_rows.push_back(std::move(processed_row));
                    
                    // Add nested field info
                    {   
                        std::lock_guard<std::mutex> lock(queue_mutex);
                        result.nested_fields_info.insert(result.nested_fields_info.end(), 
                                                        row_nested_info.begin(), 
                                                        row_nested_info.end());
                    }
                }
                
                return processed_rows;
            }));
        }
        
        // Feed rows to queue
        for (auto&& row : reader) {
            std::vector<std::string> row_data;
            row_data.reserve(result.headers.size());
            
            for (size_t i = 0; i < result.headers.size(); ++i) {
                row_data.push_back(row[i].get<std::string>());
            }
            
            {   
                std::unique_lock<std::mutex> lock(queue_mutex);
                row_queue.push(std::move(row_data));
            }
            
            queue_cv.notify_one();
            row_index++;
        }
        
        // Notify workers that we're done
        {   
            std::unique_lock<std::mutex> lock(queue_mutex);
            done = true;
        }
        queue_cv.notify_all();
        
        // Collect results
        for (auto& future : futures) {
            auto processed_rows = future.get();
            result.rows.insert(result.rows.end(), processed_rows.begin(), processed_rows.end());
        }
    } else {
        // Process rows sequentially
        for (auto&& row : reader) {
            std::vector<std::string> row_data;
            row_data.reserve(result.headers.size());
            
            for (size_t i = 0; i < result.headers.size(); ++i) {
                row_data.push_back(row[i].get<std::string>());
            }
            
            std::vector<NestedFieldInfo> row_nested_info;
            std::vector<std::string> processed_row = process_row(row_data, row_nested_info);
            
            result.rows.push_back(std::move(processed_row));
            result.nested_fields_info.insert(result.nested_fields_info.end(), 
                                            row_nested_info.begin(), 
                                            row_nested_info.end());
            
            row_index++;
        }
    }
    
    // Update statistics
    result.total_lines_processed = row_index;
    result.total_nested_fields_detected = result.nested_fields_info.size();
    result.total_nested_fields_parsed = std::count_if(result.nested_fields_info.begin(), 
                                                     result.nested_fields_info.end(), 
                                                     [](const NestedFieldInfo& info) {
                                                         return !info.flattened_fields.empty();
                                                     });
    
    return result;
}

std::vector<std::string> FusionParser::process_row(const std::vector<std::string>& row, 
                                                  std::vector<NestedFieldInfo>& nested_info) {
    std::vector<std::string> processed_row;
    processed_row.reserve(row.size());
    
    for (size_t i = 0; i < row.size(); ++i) {
        std::string field = row[i];
        std::string field_name = i < options_.csv_format.get_headers().size() ? 
                                options_.csv_format.get_headers()[i] : "field_" + std::to_string(i);
        
        NestedFieldInfo field_info;
        field_info.field_index = i;
        field_info.field_name = field_name;
        field_info.original_value = field;
        
        // Process field
        std::string processed_field = process_field(field, i, field_name, 0, field_info);
        processed_row.push_back(processed_field);
        
        // Add nested field info if applicable
        if (!field_info.format_type.empty()) {
            nested_info.push_back(std::move(field_info));
        }
    }
    
    return processed_row;
}

std::string FusionParser::process_field(const std::string& field, size_t field_index, 
                                       const std::string& field_name, size_t row_index, 
                                       NestedFieldInfo& nested_info) {
    std::string processed_field = field;
    
    if (!options_.enable_nested_format_detection) {
        return processed_field;
    }
    
    // Detect nested formats
    std::vector<FormatDetectionResult> detections = format_detector_->detect(field);
    
    if (detections.empty()) {
        return processed_field;
    }
    
    // Use the detection with highest confidence
    auto best_detection = *std::max_element(detections.begin(), detections.end(), 
                                           [](const FormatDetectionResult& a, const FormatDetectionResult& b) {
                                               return a.confidence_score < b.confidence_score;
                                           });
    
    if (best_detection.confidence_score < 0.5) {
        return processed_field; // Low confidence, treat as plain text
    }
    
    // Update nested field info
    nested_info.format_type = best_detection.format_type;
    nested_info.nested_depth = 1;
    
    try {
        // Parse the nested format
        auto parsed_value = format_parser_->parse(field, best_detection.format_type);
        nested_info.parsed_value = parsed_value;
        
        // Flatten the nested structure
        if (options_.flatten_nested_structures) {
            std::string prefix = options_.nested_field_prefix.empty() ? 
                               field_name : options_.nested_field_prefix + options_.hierarchy_separator + field_name;
            
            auto flattened = flatten_nested(parsed_value, prefix, 1);
            
            // Convert flattened map to vector of strings
            for (const auto& [key, value] : flattened) {
                nested_info.flattened_fields.push_back(key + ": " + value);
            }
            
            // Join flattened fields into a single string
            if (!nested_info.flattened_fields.empty()) {
                processed_field = csv::utility::join(nested_info.flattened_fields, "; ");
            }
        }
    } catch (const std::exception& e) {
        // Parsing failed, keep original value
        nested_info.format_type.clear();
    }
    
    return processed_field;
}

// NestedFormatDetector implementation
std::vector<FusionParser::FormatDetectionResult> NestedFormatDetector::detect(const std::string& input) const {
    std::vector<FusionParser::FormatDetectionResult> results;
    
    std::lock_guard<std::mutex> lock(mutex_);
    
    for (const auto& [format_type, detector] : detectors_) {
        auto result = detector(input);
        if (result.confidence_score > 0.0) {
            results.push_back(result);
        }
    }
    
    return results;
}

void NestedFormatDetector::register_detector(const std::string& format_type, FusionParser::CustomDetector detector) {
    std::lock_guard<std::mutex> lock(mutex_);
    detectors_[format_type] = std::move(detector);
}

void NestedFormatDetector::remove_detector(const std::string& format_type) {
    std::lock_guard<std::mutex> lock(mutex_);
    detectors_.erase(format_type);
}

bool NestedFormatDetector::is_format_supported(const std::string& format_type) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return detectors_.find(format_type) != detectors_.end();
}

std::vector<std::string> NestedFormatDetector::get_supported_formats() const {
    std::vector<std::string> formats;
    
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [format_type, detector] : detectors_) {
        formats.push_back(format_type);
    }
    
    return formats;
}

NestedFormatDetector::NestedFormatDetector() {
    // Register default detectors
    register_detector("json", [this](const std::string& input) { return detect_json(input); });
    register_detector("xml", [this](const std::string& input) { return detect_xml(input); });
    register_detector("csv", [this](const std::string& input) { return detect_csv(input); });
    register_detector("yaml", [this](const std::string& input) { return detect_yaml(input); });
}

FusionParser::FormatDetectionResult NestedFormatDetector::detect_json(const std::string& input) const {
    FusionParser::FormatDetectionResult result;
    result.format_type = "json";
    
    if (input.empty()) {
        result.confidence_score = 0.0;
        return result;
    }
    
    // Check for JSON start/end characters
    if ((input.front() == '{' && input.back() == '}') || (input.front() == '[' && input.back() == ']')) {
        if (is_valid_json(input)) {
            result.confidence_score = 0.95;
        } else {
            result.confidence_score = 0.2;
        }
    } else {
        result.confidence_score = 0.0;
    }
    
    if (result.confidence_score > 0.0) {
        result.start_position = 0;
        result.end_position = input.size();
        result.format_features["valid_json"] = result.confidence_score > 0.5 ? 1.0 : 0.0;
    }
    
    return result;
}

FusionParser::FormatDetectionResult NestedFormatDetector::detect_xml(const std::string& input) const {
    FusionParser::FormatDetectionResult result;
    result.format_type = "xml";
    
    if (input.empty()) {
        result.confidence_score = 0.0;
        return result;
    }
    
    // Check for XML declaration or root tag
    std::regex xml_declaration_re(R"(^\s*<\?xml)i");
    std::regex xml_root_tag_re(R"(^\s*<[^>]+>.*</[^>]+>\s*$)s");
    
    bool has_declaration = std::regex_search(input, xml_declaration_re);
    bool has_root_tag = std::regex_search(input, xml_root_tag_re);
    
    if (has_declaration || has_root_tag) {
        if (is_valid_xml(input)) {
            result.confidence_score = 0.9;
        } else {
            result.confidence_score = 0.15;
        }
    } else {
        result.confidence_score = 0.0;
    }
    
    if (result.confidence_score > 0.0) {
        result.start_position = 0;
        result.end_position = input.size();
        result.format_features["has_declaration"] = has_declaration ? 1.0 : 0.0;
        result.format_features["has_root_tag"] = has_root_tag ? 1.0 : 0.0;
    }
    
    return result;
}

FusionParser::FormatDetectionResult NestedFormatDetector::detect_csv(const std::string& input) const {
    FusionParser::FormatDetectionResult result;
    result.format_type = "csv";
    
    if (input.empty()) {
        result.confidence_score = 0.0;
        return result;
    }
    
    // Count commas and newlines
    size_t comma_count = std::count(input.begin(), input.end(), ',');
    size_t newline_count = std::count(input.begin(), input.end(), '\n');
    
    // Check if it looks like CSV
    if (comma_count > 0 && newline_count > 0) {
        // Calculate average fields per line
        double avg_fields = static_cast<double>(comma_count) / (newline_count + 1);
        
        if (avg_fields >= 2.0) {
            if (is_valid_csv(input)) {
                result.confidence_score = 0.85;
            } else {
                result.confidence_score = 0.1;
            }
        }
    }
    
    if (result.confidence_score > 0.0) {
        result.start_position = 0;
        result.end_position = input.size();
        result.format_features["comma_count"] = static_cast<double>(comma_count);
        result.format_features["newline_count"] = static_cast<double>(newline_count);
    }
    
    return result;
}

FusionParser::FormatDetectionResult NestedFormatDetector::detect_yaml(const std::string& input) const {
    FusionParser::FormatDetectionResult result;
    result.format_type = "yaml";
    
    if (input.empty()) {
        result.confidence_score = 0.0;
        return result;
    }
    
    // Check for YAML features
    std::regex yaml_dash_re(R"(^\s*-\s+)m");
    std::regex yaml_colon_re(R"(^\s*[^\s:]+:\s+)m");
    
    size_t dash_count = std::distance(std::sregex_iterator(input.begin(), input.end(), yaml_dash_re), 
                                     std::sregex_iterator());
    size_t colon_count = std::distance(std::sregex_iterator(input.begin(), input.end(), yaml_colon_re), 
                                      std::sregex_iterator());
    
    if (dash_count > 0 || colon_count > 0) {
        if (is_valid_yaml(input)) {
            result.confidence_score = 0.8;
        } else {
            result.confidence_score = 0.1;
        }
    }
    
    if (result.confidence_score > 0.0) {
        result.start_position = 0;
        result.end_position = input.size();
        result.format_features["dash_count"] = static_cast<double>(dash_count);
        result.format_features["colon_count"] = static_cast<double>(colon_count);
    }
    
    return result;
}

bool NestedFormatDetector::is_valid_json(const std::string& input) const {
    try {
        json::parse(input);
        return true;
    } catch (const json::parse_error&) {
        return false;
    }
}

bool NestedFormatDetector::is_valid_xml(const std::string& input) const {
    try {
        pugi::xml_document doc;
        return doc.load_string(input.c_str(), pugi::parse_default | pugi::parse_declaration) == pugi::status_ok;
    } catch (const std::exception&) {
        return false;
    }
}

bool NestedFormatDetector::is_valid_csv(const std::string& input) const {
    try {
        std::istringstream stream(input);
        csv::CSVReader reader(stream);
        return reader.get_field_count() > 1;
    } catch (const std::exception&) {
        return false;
    }
}

bool NestedFormatDetector::is_valid_yaml(const std::string& input) const {
    try {
        YAML::Load(input);
        return true;
    } catch (const YAML::ParserException&) {
        return false;
    }
}

// NestedFormatParser implementation
std::variant<std::map<std::string, std::string>, std::vector<std::string>> NestedFormatParser::parse(
    const std::string& input, const std::string& format_type) const {
    
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = parsers_.find(format_type);
    if (it == parsers_.end()) {
        throw FusionException("Unsupported format type: " + format_type);
    }
    
    return it->second(input);
}

void NestedFormatParser::register_parser(const std::string& format_type, FusionParser::CustomParser parser) {
    std::lock_guard<std::mutex> lock(mutex_);
    parsers_[format_type] = std::move(parser);
}

void NestedFormatParser::remove_parser(const std::string& format_type) {
    std::lock_guard<std::mutex> lock(mutex_);
    parsers_.erase(format_type);
}

bool NestedFormatParser::is_format_supported(const std::string& format_type) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return parsers_.find(format_type) != parsers_.end();
}

std::vector<std::string> NestedFormatParser::get_supported_formats() const {
    std::vector<std::string> formats;
    
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [format_type, parser] : parsers_) {
        formats.push_back(format_type);
    }
    
    return formats;
}

NestedFormatParser::NestedFormatParser() {
    // Register default parsers
    register_parser("json", [this](const std::string& input) { return parse_json(input); });
    register_parser("xml", [this](const std::string& input) { return parse_xml(input); });
    register_parser("csv", [this](const std::string& input) { return parse_csv(input); });
    register_parser("yaml", [this](const std::string& input) { return parse_yaml(input); });
}

std::map<std::string, std::string> NestedFormatParser::parse_json(const std::string& input) const {
    std::map<std::string, std::string> result;
    
    try {
        json j = json::parse(input);
        
        // Recursively flatten JSON
        std::function<void(const json&, const std::string&)> flatten = 
            [&](const json& j, const std::string& prefix) {
                if (j.is_object()) {
                    for (auto it = j.begin(); it != j.end(); ++it) {
                        std::string new_prefix = prefix.empty() ? it.key() : prefix + "." + it.key();
                        flatten(it.value(), new_prefix);
                    }
                } else if (j.is_array()) {
                    for (size_t i = 0; i < j.size(); ++i) {
                        std::string new_prefix = prefix.empty() ? std::to_string(i) : prefix + "." + std::to_string(i);
                        flatten(j[i], new_prefix);
                    }
                } else if (!j.is_null()) {
                    result[prefix] = j.dump();
                }
            };
        
        flatten(j, "");
    } catch (const json::parse_error& e) {
        throw FusionException("JSON parsing error: " + std::string(e.what()));
    }
    
    return result;
}

std::map<std::string, std::string> NestedFormatParser::parse_xml(const std::string& input) const {
    std::map<std::string, std::string> result;
    
    try {
        pugi::xml_document doc;
        pugi::xml_parse_result parse_result = doc.load_string(input.c_str());
        
        if (!parse_result) {
            throw FusionException("XML parsing error: " + std::string(parse_result.description()));
        }
        
        // Recursively flatten XML
        std::function<void(const pugi::xml_node&, const std::string&)> flatten = 
            [&](const pugi::xml_node& node, const std::string& prefix) {
                // Add node text
                if (node.text()) {
                    std::string text = node.text().get();
                    if (!text.empty() && !csv::utility::is_whitespace(text)) {
                        result[prefix] = text;
                    }
                }
                
                // Add attributes
                for (pugi::xml_attribute attr = node.first_attribute(); attr; attr = attr.next_attribute()) {
                    std::string attr_name = prefix + ".@" + attr.name();
                    result[attr_name] = attr.value();
                }
                
                // Recurse into child nodes
                for (pugi::xml_node child = node.first_child(); child; child = child.next_sibling()) {
                    if (child.type() == pugi::node_element) {
                        std::string child_name = prefix.empty() ? child.name() : prefix + "." + child.name();
                        flatten(child, child_name);
                    }
                }
            };
        
        flatten(doc, "");
    } catch (const std::exception& e) {
        throw FusionException("XML parsing error: " + std::string(e.what()));
    }
    
    return result;
}

std::vector<std::string> NestedFormatParser::parse_csv(const std::string& input) const {
    std::vector<std::string> result;
    
    try {
        std::istringstream stream(input);
        csv::CSVReader reader(stream);
        
        // Get headers
        auto headers = reader.get_headers();
        
        // Process rows
        for (auto&& row : reader) {
            for (size_t i = 0; i < headers.size(); ++i) {
                std::string value = row[i].get<std::string>();
                result.push_back(headers[i] + ": " + value);
            }
        }
    } catch (const std::exception& e) {
        throw FusionException("CSV parsing error: " + std::string(e.what()));
    }
    
    return result;
}

std::map<std::string, std::string> NestedFormatParser::parse_yaml(const std::string& input) const {
    std::map<std::string, std::string> result;
    
    try {
        YAML::Node node = YAML::Load(input);
        
        // Recursively flatten YAML
        std::function<void(const YAML::Node&, const std::string&)> flatten = 
            [&](const YAML::Node& node, const std::string& prefix) {
                if (node.IsMap()) {
                    for (auto it = node.begin(); it != node.end(); ++it) {
                        std::string key = it->first.as<std::string>();
                        std::string new_prefix = prefix.empty() ? key : prefix + "." + key;
                        flatten(it->second, new_prefix);
                    }
                } else if (node.IsSequence()) {
                    for (size_t i = 0; i < node.size(); ++i) {
                        std::string new_prefix = prefix.empty() ? std::to_string(i) : prefix + "." + std::to_string(i);
                        flatten(node[i], new_prefix);
                    }
                } else if (!node.IsNull()) {
                    try {
                        result[prefix] = node.as<std::string>();
                    } catch (const YAML::BadConversion&) {
                        // Ignore non-string values
                    }
                }
            };
        
        flatten(node, "");
    } catch (const YAML::ParserException& e) {
        throw FusionException("YAML parsing error: " + std::string(e.what()));
    }
    
    return result;
}

// FusionResultProcessor implementation
void FusionResultProcessor::process(FusionResult& result) const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    // Apply default processors first
    flatten_result(result);
    add_metadata(result);
    optimize_memory(result);
    
    // Apply custom processors
    for (auto& processor : processors_) {
        processor(result);
    }
}

void FusionResultProcessor::register_processor(FusionParser::CustomProcessor processor) {
    std::lock_guard<std::mutex> lock(mutex_);
    processors_.push_back(std::move(processor));
}

void FusionResultProcessor::remove_processor(size_t index) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (index < processors_.size()) {
        processors_.erase(processors_.begin() + index);
    }
}

void FusionResultProcessor::clear_processors() {
    std::lock_guard<std::mutex> lock(mutex_);
    processors_.clear();
}

FusionResultProcessor::FusionResultProcessor() {
    // No custom processors registered by default
}

void FusionResultProcessor::flatten_result(FusionResult& result) const {
    // If we already flattened nested structures during parsing, nothing to do
    if (result.nested_fields_info.empty()) {
        return;
    }
    
    // Create a map of field index to flattened fields
    std::map<size_t, std::vector<std::string>> field_flattened_map;
    
    for (const auto& nested_info : result.nested_fields_info) {
        if (!nested_info.flattened_fields.empty()) {
            field_flattened_map[nested_info.field_index] = nested_info.flattened_fields;
        }
    }
    
    // If no fields were flattened, return
    if (field_flattened_map.empty()) {
        return;
    }
    
    // Create new headers with flattened fields
    std::vector<std::string> new_headers;
    
    for (size_t i = 0; i < result.headers.size(); ++i) {
        auto it = field_flattened_map.find(i);
        if (it != field_flattened_map.end()) {
            // Add flattened fields as new headers
            new_headers.insert(new_headers.end(), it->second.begin(), it->second.end());
        } else {
            // Keep original header
            new_headers.push_back(result.headers[i]);
        }
    }
    
    // Create new rows with flattened fields
    std::vector<std::vector<std::string>> new_rows;
    
    for (const auto& row : result.rows) {
        std::vector<std::string> new_row;
        
        for (size_t i = 0; i < row.size(); ++i) {
            auto it = field_flattened_map.find(i);
            if (it != field_flattened_map.end()) {
                // Add flattened fields
                new_row.insert(new_row.end(), it->second.begin(), it->second.end());
            } else {
                // Keep original value
                new_row.push_back(row[i]);
            }
        }
        
        new_rows.push_back(std::move(new_row));
    }
    
    // Update result
    result.headers = std::move(new_headers);
    result.rows = std::move(new_rows);
}

void FusionResultProcessor::add_metadata(FusionResult& result) const {
    // Add metadata to headers if enabled
    if (result.headers.empty() || (!result.options.include_source_field && !result.options.include_nested_depth)) {
        return;
    }
    
    // Create new headers with metadata fields
    std::vector<std::string> new_headers = result.headers;
    
    if (result.options.include_source_field) {
        new_headers.push_back(result.options.source_field_name);
    }
    
    if (result.options.include_nested_depth) {
        new_headers.push_back(result.options.depth_field_name);
    }
    
    // Create new rows with metadata
    std::vector<std::vector<std::string>> new_rows;
    
    for (const auto& row : result.rows) {
        std::vector<std::string> new_row = row;
        
        if (result.options.include_source_field) {
            new_row.push_back("csv"); // Default source is CSV
        }
        
        if (result.options.include_nested_depth) {
            new_row.push_back("0"); // Default depth is 0 for top-level fields
        }
        
        new_rows.push_back(std::move(new_row));
    }
    
    // Update result
    result.headers = std::move(new_headers);
    result.rows = std::move(new_rows);
}

void FusionResultProcessor::optimize_memory(FusionResult& result) const {
    // Shrink vectors to fit
    result.headers.shrink_to_fit();
    
    for (auto& row : result.rows) {
        row.shrink_to_fit();
    }
    
    result.nested_fields_info.shrink_to_fit();
}

} // namespace fusion
} // namespace csv