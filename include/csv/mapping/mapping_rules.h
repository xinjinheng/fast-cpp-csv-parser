#ifndef MAPPING_RULES_H
#define MAPPING_RULES_H

#include "csv/mapping/type_info.h"
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <functional>
#include <stdexcept>

namespace csv {
namespace mapping {

class MappingRules {
public:
    struct FieldMapping {
        std::string csv_field_name;
        std::string struct_field_path;
        FieldInfo::FieldType field_type;
        std::string default_value;
        bool required;
        std::function<std::string(const std::string&)> converter;
    };

    struct MappingConfig {
        std::string csv_delimiter = ",";
        std::string csv_quote_char = "\"";
        std::string csv_line_ending = "\n";
        bool has_header = true;
        bool trim_fields = true;
        bool auto_detect_types = true;
        std::vector<std::string> csv_header;
    };

    MappingRules() = default;
    ~MappingRules() = default;

    // Set mapping configuration
    void set_config(const MappingConfig& config) {
        config_ = config;
    }

    const MappingConfig& get_config() const {
        return config_;
    }

    // Add a field mapping
    void add_field_mapping(const FieldMapping& mapping) {
        field_mappings_.push_back(mapping);
    }

    // Add multiple field mappings
    void add_field_mappings(const std::vector<FieldMapping>& mappings) {
        field_mappings_.insert(field_mappings_.end(), mappings.begin(), mappings.end());
    }

    // Get all field mappings
    const std::vector<FieldMapping>& get_field_mappings() const {
        return field_mappings_;
    }

    // Clear all mappings
    void clear() {
        field_mappings_.clear();
    }

    // Generate mapping rules from type info
    template <typename T>
    void generate_from_type_info() {
        const TypeInfo* type_info = TypeInfo::get_type_info<T>();
        if (!type_info) {
            throw std::runtime_error("Type info not found for type: " + std::string(typeid(T).name()));
        }

        generate_mappings_from_type(type_info, "");
    }

    // Generate mapping rules from CSV header
    void generate_from_csv_header(const std::vector<std::string>& csv_header) {
        config_.csv_header = csv_header;
        config_.has_header = true;

        // Create a simple 1:1 mapping
        for (const std::string& field_name : csv_header) {
            FieldMapping mapping;
            mapping.csv_field_name = field_name;
            mapping.struct_field_path = field_name;
            mapping.field_type = FieldInfo::FieldType::UNKNOWN;
            mapping.default_value = "";
            mapping.required = false;
            field_mappings_.push_back(mapping);
        }
    }

    // Validate mapping rules
    void validate() const {
        if (field_mappings_.empty()) {
            throw std::runtime_error("No field mappings defined");
        }

        // Check for duplicate CSV field names
        std::map<std::string, int> csv_field_counts;
        for (const auto& mapping : field_mappings_) {
            if (csv_field_counts[mapping.csv_field_name]++ > 0) {
                throw std::runtime_error("Duplicate CSV field name: " + mapping.csv_field_name);
            }
        }

        // Check for required fields with no default value
        for (const auto& mapping : field_mappings_) {
            if (mapping.required && mapping.default_value.empty()) {
                throw std::runtime_error("Required field has no default value: " + mapping.csv_field_name);
            }
        }
    }

private:
    MappingConfig config_;
    std::vector<FieldMapping> field_mappings_;

    // Recursive helper to generate mappings from type info
    void generate_mappings_from_type(const TypeInfo* type_info, const std::string& parent_path) {
        for (const auto& field : type_info->get_fields()) {
            std::string field_path = parent_path.empty() ? field->get_name() : parent_path + "." + field->get_name();

            switch (field->get_type()) {
                case FieldInfo::FieldType::STRUCT:
                    if (const StructFieldInfo* struct_field = dynamic_cast<const StructFieldInfo*>(field.get())) {
                        generate_mappings_from_type(struct_field->get_struct_type(), field_path);
                    }
                    break;

                case FieldInfo::FieldType::VECTOR:
                case FieldInfo::FieldType::MAP:
                    // For complex types, we'll create a single mapping that will be serialized/deserialized as JSON
                    add_field_mapping({
                        field_path,
                        field_path,
                        field->get_type(),
                        "",
                        false,
                        [](const std::string& value) { return value; }
                    });
                    break;

                default:
                    add_field_mapping({
                        field_path,
                        field_path,
                        field->get_type(),
                        "",
                        false,
                        [](const std::string& value) { return value; }
                    });
                    break;
            }
        }
    }
};

class CSVSerializer {
public:
    explicit CSVSerializer(const MappingRules& rules)
        : rules_(rules) {}

    // Serialize a single object to CSV line
    template <typename T>
    std::string serialize(const T& obj) const {
        std::ostringstream oss;
        const auto& mappings = rules_.get_field_mappings();
        const auto& config = rules_.get_config();

        for (size_t i = 0; i < mappings.size(); ++i) {
            if (i > 0) {
                oss << config.csv_delimiter;
            }

            std::string value = serialize_field(obj, mappings[i].struct_field_path);
            oss << escape_field(value, config);
        }

        oss << config.csv_line_ending;
        return oss.str();
    }

    // Serialize multiple objects to CSV content
    template <typename T>
    std::string serialize(const std::vector<T>& objects) const {
        std::ostringstream oss;
        const auto& config = rules_.get_config();

        // Write header if needed
        if (config.has_header) {
            write_header(oss);
        }

        // Write data rows
        for (const auto& obj : objects) {
            oss << serialize(obj);
        }

        return oss.str();
    }

    // Serialize object to CSV file
    template <typename T>
    void serialize_to_file(const T& obj, const std::string& filename) const {
        std::ofstream file(filename);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open file: " + filename);
        }

        file << serialize(obj);
        file.close();
    }

    // Serialize multiple objects to CSV file
    template <typename T>
    void serialize_to_file(const std::vector<T>& objects, const std::string& filename) const {
        std::ofstream file(filename);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open file: " + filename);
        }

        file << serialize(objects);
        file.close();
    }

private:
    const MappingRules& rules_;

    // Write CSV header
    void write_header(std::ostream& os) const {
        const auto& mappings = rules_.get_field_mappings();
        const auto& config = rules_.get_config();

        for (size_t i = 0; i < mappings.size(); ++i) {
            if (i > 0) {
                os << config.csv_delimiter;
            }
            os << escape_field(mappings[i].csv_field_name, config);
        }
        os << config.csv_line_ending;
    }

    // Escape CSV field
    std::string escape_field(const std::string& field, const MappingRules::MappingConfig& config) const {
        if (field.empty()) {
            return "";
        }

        // Check if field needs to be quoted
        bool needs_quoting = false;
        if (field.find(config.csv_delimiter) != std::string::npos ||
            field.find(config.csv_quote_char) != std::string::npos ||
            field.find('\n') != std::string::npos ||
            field.find('\r') != std::string::npos ||
            field.find(' ') != std::string::npos) {
            needs_quoting = true;
        }

        if (!needs_quoting) {
            return field;
        }

        // Escape quotes
        std::string escaped_field = field;
        size_t pos = 0;
        while ((pos = escaped_field.find(config.csv_quote_char, pos)) != std::string::npos) {
            escaped_field.insert(pos, config.csv_quote_char);
            pos += 2;
        }

        // Wrap in quotes
        return config.csv_quote_char + escaped_field + config.csv_quote_char;
    }

    // Recursive field serialization
    template <typename T>
    std::string serialize_field(const T& obj, const std::string& field_path) const {
        // Find the field mapping
        const auto& mappings = rules_.get_field_mappings();
        auto it = std::find_if(mappings.begin(), mappings.end(),
            [&field_path](const MappingRules::FieldMapping& mapping) {
                return mapping.struct_field_path == field_path;
            });

        if (it == mappings.end()) {
            throw std::runtime_error("Field mapping not found: " + field_path);
        }

        const MappingRules::FieldMapping& mapping = *it;

        // Split field path into components
        std::vector<std::string> path_components;
        std::stringstream ss(field_path);
        std::string component;
        while (std::getline(ss, component, '.')) {
            path_components.push_back(component);
        }

        // Recursively access the field
        const void* current_ptr = &obj;
        const TypeInfo* current_type = TypeInfo::get_type_info<T>();

        for (size_t i = 0; i < path_components.size(); ++i) {
            const std::string& component_name = path_components[i];
            const FieldInfo* field_info = current_type->get_field(component_name);

            if (!field_info) {
                throw std::runtime_error("Field not found: " + component_name);
            }

            // Get the address of the field
            // This is a simplified implementation - in reality, we'd need to use
            // offsetof and handle inheritance properly
            const char* char_ptr = static_cast<const char*>(current_ptr);
            size_t offset = 0; // This should be calculated based on the field's position
            current_ptr = static_cast<const void*>(char_ptr + offset);

            // Update current type for next iteration
            switch (field_info->get_type()) {
                case FieldInfo::FieldType::STRUCT:
                    if (const StructFieldInfo* struct_field = dynamic_cast<const StructFieldInfo*>(field_info)) {
                        current_type = struct_field->get_struct_type();
                    } else {
                        throw std::runtime_error("Invalid struct field: " + component_name);
                    }
                    break;

                default:
                    // For non-struct fields, this is the last component
                    if (i != path_components.size() - 1) {
                        throw std::runtime_error("Invalid field path: " + field_path);
                    }
                    break;
            }
        }

        // Serialize the final field value
        return detail::serialize_field(*static_cast<const typename std::decay<T>::type*>(current_ptr));
    }
};

class CSVDeserializer {
public:
    explicit CSVDeserializer(const MappingRules& rules)
        : rules_(rules) {}

    // Deserialize a single CSV line to object
    template <typename T>
    T deserialize(const std::string& csv_line) const {
        T obj;
        deserialize_into(csv_line, obj);
        return obj;
    }

    // Deserialize a single CSV line into existing object
    template <typename T>
    void deserialize_into(const std::string& csv_line, T& obj) const {
        // Parse CSV line into fields
        std::vector<std::string> fields = parse_csv_line(csv_line);
        const auto& mappings = rules_.get_field_mappings();

        if (fields.size() != mappings.size()) {
            throw std::runtime_error("CSV line has incorrect number of fields");
        }

        // Deserialize each field
        for (size_t i = 0; i < mappings.size(); ++i) {
            const MappingRules::FieldMapping& mapping = mappings[i];
            std::string field_value = fields[i];

            // Apply converter if specified
            if (mapping.converter) {
                field_value = mapping.converter(field_value);
            }

            // Deserialize the field into the object
            deserialize_field(obj, mapping.struct_field_path, field_value);
        }
    }

    // Deserialize CSV content to objects
    template <typename T>
    std::vector<T> deserialize(const std::string& csv_content) const {
        std::vector<T> objects;
        std::istringstream ss(csv_content);
        std::string line;
        bool first_line = true;

        while (std::getline(ss, line)) {
            if (line.empty()) {
                continue;
            }

            // Skip header if needed
            if (first_line && rules_.get_config().has_header) {
                first_line = false;
                continue;
            }

            objects.push_back(deserialize<T>(line));
        }

        return objects;
    }

    // Deserialize CSV file to objects
    template <typename T>
    std::vector<T> deserialize_from_file(const std::string& filename) const {
        std::ifstream file(filename);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open file: " + filename);
        }

        std::vector<T> objects;
        std::string line;
        bool first_line = true;

        while (std::getline(file, line)) {
            if (line.empty()) {
                continue;
            }

            // Skip header if needed
            if (first_line && rules_.get_config().has_header) {
                first_line = false;
                continue;
            }

            objects.push_back(deserialize<T>(line));
        }

        file.close();
        return objects;
    }

private:
    const MappingRules& rules_;

    // Parse CSV line into fields
    std::vector<std::string> parse_csv_line(const std::string& line) const {
        std::vector<std::string> fields;
        const auto& config = rules_.get_config();
        std::string current_field;
        bool inside_quotes = false;
        bool escape_next = false;

        for (char c : line) {
            if (escape_next) {
                current_field += c;
                escape_next = false;
            } else if (c == config.csv_quote_char[0]) {
                inside_quotes = !inside_quotes;
                current_field += c;
            } else if (!inside_quotes && c == config.csv_delimiter[0]) {
                // Remove quotes from field
                if (!current_field.empty() &&
                    current_field.front() == config.csv_quote_char[0] &&
                    current_field.back() == config.csv_quote_char[0]) {
                    current_field = current_field.substr(1, current_field.size() - 2);
                    
                    // Unescape quotes
                    size_t pos = 0;
                    while ((pos = current_field.find(config.csv_quote_char + config.csv_quote_char, pos)) != std::string::npos) {
                        current_field.replace(pos, 2, config.csv_quote_char);
                        pos += 1;
                    }
                }

                // Trim field if needed
                if (config.trim_fields) {
                    current_field = trim(current_field);
                }

                fields.push_back(current_field);
                current_field.clear();
            } else {
                current_field += c;
            }
        }

        // Add the last field
        if (!current_field.empty() &&
            current_field.front() == config.csv_quote_char[0] &&
            current_field.back() == config.csv_quote_char[0]) {
            current_field = current_field.substr(1, current_field.size() - 2);
            
            // Unescape quotes
            size_t pos = 0;
            while ((pos = current_field.find(config.csv_quote_char + config.csv_quote_char, pos)) != std::string::npos) {
                current_field.replace(pos, 2, config.csv_quote_char);
                pos += 1;
            }
        }

        // Trim field if needed
        if (config.trim_fields) {
            current_field = trim(current_field);
        }

        fields.push_back(current_field);

        return fields;
    }

    // Trim whitespace from string
    std::string trim(const std::string& str) const {
        size_t first = str.find_first_not_of(" 	\n\r");
        if (first == std::string::npos) {
            return "";
        }
        size_t last = str.find_last_not_of(" 	\n\r");
        return str.substr(first, last - first + 1);
    }

    // Recursive field deserialization
    template <typename T>
    void deserialize_field(T& obj, const std::string& field_path, const std::string& value) const {
        // Find the field mapping
        const auto& mappings = rules_.get_field_mappings();
        auto it = std::find_if(mappings.begin(), mappings.end(),
            [&field_path](const MappingRules::FieldMapping& mapping) {
                return mapping.struct_field_path == field_path;
            });

        if (it == mappings.end()) {
            throw std::runtime_error("Field mapping not found: " + field_path);
        }

        const MappingRules::FieldMapping& mapping = *it;

        // Split field path into components
        std::vector<std::string> path_components;
        std::stringstream ss(field_path);
        std::string component;
        while (std::getline(ss, component, '.')) {
            path_components.push_back(component);
        }

        // Recursively access the field
        void* current_ptr = &obj;
        const TypeInfo* current_type = TypeInfo::get_type_info<T>();

        for (size_t i = 0; i < path_components.size(); ++i) {
            const std::string& component_name = path_components[i];
            const FieldInfo* field_info = current_type->get_field(component_name);

            if (!field_info) {
                throw std::runtime_error("Field not found: " + component_name);
            }

            // Get the address of the field
            // This is a simplified implementation - in reality, we'd need to use
            // offsetof and handle inheritance properly
            char* char_ptr = static_cast<char*>(current_ptr);
            size_t offset = 0; // This should be calculated based on the field's position
            current_ptr = static_cast<void*>(char_ptr + offset);

            // Update current type for next iteration
            switch (field_info->get_type()) {
                case FieldInfo::FieldType::STRUCT:
                    if (const StructFieldInfo* struct_field = dynamic_cast<const StructFieldInfo*>(field_info)) {
                        current_type = struct_field->get_struct_type();
                    } else {
                        throw std::runtime_error("Invalid struct field: " + component_name);
                    }
                    break;

                default:
                    // For non-struct fields, this is the last component
                    if (i != path_components.size() - 1) {
                        throw std::runtime_error("Invalid field path: " + field_path);
                    }
                    break;
            }
        }

        // Deserialize the field value
        detail::deserialize_field(value, *static_cast<typename std::decay<T>::type*>(current_ptr));
    }
};

class MappingException : public std::runtime_error {
public:
    explicit MappingException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace mapping
} // namespace csv

#endif // MAPPING_RULES_H