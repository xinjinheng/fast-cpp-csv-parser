#include "csv/mapping/mapping_rules.h"
#include "csv/mapping/type_info.h"
#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>
#include <boost/date_time/posix_time/posix_time.hpp>
#include <boost/date_time/posix_time/posix_time_io.hpp>
#include <boost/algorithm/string.hpp>
#include <sstream>
#include <stdexcept>

namespace csv {
namespace mapping {
namespace detail {

// Serialize specializations for complex types

template <>
std::string serialize_field(const std::vector<std::string>& value) {
    boost::property_tree::ptree pt;
    for (const auto& item : value) {
        boost::property_tree::ptree child;
        child.put_value(item);
        pt.push_back(std::make_pair("", child));
    }

    std::ostringstream oss;
    boost::property_tree::json_parser::write_json(oss, pt, false);
    return oss.str();
}

// TODO: Add more vector specializations

template <>
std::string serialize_field(const std::map<std::string, std::string>& value) {
    boost::property_tree::ptree pt;
    for (const auto& pair : value) {
        pt.put(pair.first, pair.second);
    }

    std::ostringstream oss;
    boost::property_tree::json_parser::write_json(oss, pt, false);
    return oss.str();
}

// TODO: Add more map specializations

template <>
std::string serialize_field(const boost::posix_time::ptime& value) {
    std::ostringstream oss;
    oss.imbue(std::locale(std::cout.getloc(), new boost::posix_time::time_facet("%Y-%m-%dT%H:%M:%S%f%Q")));
    oss << value;
    return oss.str();
}

// Deserialize specializations for complex types

template <>
void deserialize_field(const std::string& value, std::vector<std::string>& result) {
    if (value.empty()) {
        result.clear();
        return;
    }

    try {
        std::istringstream iss(value);
        boost::property_tree::ptree pt;
        boost::property_tree::json_parser::read_json(iss, pt);

        result.clear();
        for (const auto& child : pt) {
            result.push_back(child.second.get_value<std::string>());
        }
    } catch (const std::exception& e) {
        throw MappingException("Failed to deserialize vector: " + std::string(e.what()));
    }
}

// TODO: Add more vector specializations

template <>
void deserialize_field(const std::string& value, std::map<std::string, std::string>& result) {
    if (value.empty()) {
        result.clear();
        return;
    }

    try {
        std::istringstream iss(value);
        boost::property_tree::ptree pt;
        boost::property_tree::json_parser::read_json(iss, pt);

        result.clear();
        for (const auto& child : pt) {
            result[child.first] = child.second.get_value<std::string>();
        }
    } catch (const std::exception& e) {
        throw MappingException("Failed to deserialize map: " + std::string(e.what()));
    }
}

// TODO: Add more map specializations

template <>
void deserialize_field(const std::string& value, boost::posix_time::ptime& result) {
    if (value.empty()) {
        result = boost::posix_time::not_a_date_time;
        return;
    }

    try {
        // Try multiple date formats
        std::vector<std::string> formats = {
            "%Y-%m-%dT%H:%M:%S",
            "%Y-%m-%dT%H:%M:%S%f",
            "%Y-%m-%dT%H:%M:%S.%f",
            "%Y-%m-%d %H:%M:%S",
            "%Y-%m-%d"
        };

        for (const auto& format : formats) {
            try {
                std::istringstream iss(value);
                iss.imbue(std::locale(std::cout.getloc(), new boost::posix_time::time_input_facet(format)));
                iss >> result;
                if (!iss.fail() && iss.eof()) {
                    return;
                }
            } catch (...) {
                continue;
            }
        }

        throw MappingException("Unsupported date format: " + value);
    } catch (const std::exception& e) {
        throw MappingException("Failed to deserialize date: " + std::string(e.what()));
    }
}

// Base64 encoding/decoding

static const std::string base64_chars = 
             "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
             "abcdefghijklmnopqrstuvwxyz"
             "0123456789+/";

static inline bool is_base64(unsigned char c) {
    return (isalnum(c) || (c == '+') || (c == '/'));
}

std::string base64_encode(const std::vector<unsigned char>& bytes) {
    std::string ret;
    int i = 0;
    int j = 0;
    unsigned char char_array_3[3];
    unsigned char char_array_4[4];
    const unsigned char* bytes_to_encode = bytes.data();
    size_t in_len = bytes.size();

    while (in_len--) {
        char_array_3[i++] = *(bytes_to_encode++);
        if (i == 3) {
            char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
            char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
            char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
            char_array_4[3] = char_array_3[2] & 0x3f;

            for(i = 0; (i <4) ; i++)
                ret += base64_chars[char_array_4[i]];
            i = 0;
        }
    }

    if (i) {
        for(j = i; j < 3; j++)
            char_array_3[j] = '\0';

        char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
        char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
        char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
        char_array_4[3] = char_array_3[2] & 0x3f;

        for (j = 0; (j < i + 1); j++)
            ret += base64_chars[char_array_4[j]];

        while((i++ < 3))
            ret += '=';
    }

    return ret;
}

std::vector<unsigned char> base64_decode(const std::string& encoded_string) {
    size_t in_len = encoded_string.size();
    int i = 0;
    int j = 0;
    int in_ = 0;
    unsigned char char_array_4[4], char_array_3[3];
    std::vector<unsigned char> ret;

    while (in_len-- && ( encoded_string[in_] != '=') && is_base64(encoded_string[in_])) {
        char_array_4[i++] = encoded_string[in_]; in_++;
        if (i ==4) {
            for (i = 0; i <4; i++)
                char_array_4[i] = base64_chars.find(char_array_4[i]);

            char_array_3[0] = (char_array_4[0] << 2) + ((char_array_4[1] & 0x30) >> 4);
            char_array_3[1] = ((char_array_4[1] & 0xf) << 4) + ((char_array_4[2] & 0x3c) >> 2);
            char_array_3[2] = ((char_array_4[2] & 0x3) << 6) + char_array_4[3];

            for (i = 0; (i < 3); i++)
                ret.push_back(char_array_3[i]);
            i = 0;
        }
    }

    if (i) {
        for (j = i; j <4; j++)
            char_array_4[j] = 0;

        for (j = 0; j <4; j++)
            char_array_4[j] = base64_chars.find(char_array_4[j]);

        char_array_3[0] = (char_array_4[0] << 2) + ((char_array_4[1] & 0x30) >> 4);
        char_array_3[1] = ((char_array_4[1] & 0xf) << 4) + ((char_array_4[2] & 0x3c) >> 2);
        char_array_3[2] = ((char_array_4[2] & 0x3) << 6) + char_array_4[3];

        for (j = 0; (j < i - 1); j++) ret.push_back(char_array_3[j]);
    }

    return ret;
}

// Binary data serialization/deserialization
template <>
std::string serialize_field(const std::vector<unsigned char>& value) {
    return base64_encode(value);
}

template <>
void deserialize_field(const std::string& value, std::vector<unsigned char>& result) {
    if (value.empty()) {
        result.clear();
        return;
    }
    result = base64_decode(value);
}

// Type deduction helper
FieldInfo::FieldType deduce_field_type(const std::string& value) {
    // Check if it's a boolean
    if (value == "true" || value == "false" ||
        value == "True" || value == "False" ||
        value == "TRUE" || value == "FALSE") {
        return FieldInfo::FieldType::BOOLEAN;
    }

    // Check if it's an integer
    try {
        std::stoll(value);
        return FieldInfo::FieldType::INTEGER;
    } catch (...) {
        // Not an integer
    }

    // Check if it's a float
    try {
        std::stod(value);
        return FieldInfo::FieldType::FLOAT;
    } catch (...) {
        // Not a float
    }

    // Check if it's a date/time
    try {
        boost::posix_time::ptime date;
        deserialize_field(value, date);
        if (date != boost::posix_time::not_a_date_time) {
            return FieldInfo::FieldType::DATE_TIME;
        }
    } catch (...) {
        // Not a date/time
    }

    // Check if it's base64 encoded binary
    try {
        // Base64 must be multiple of 4 characters
        if (value.size() % 4 == 0) {
            // Check if all characters are valid base64
            bool all_base64 = true;
            for (char c : value) {
                if (!is_base64(static_cast<unsigned char>(c)) && c != '=') {
                    all_base64 = false;
                    break;
                }
            }

            if (all_base64) {
                // Try to decode
                std::vector<unsigned char> binary = base64_decode(value);
                // If decoding succeeded and we got some data, it's probably binary
                if (!binary.empty()) {
                    return FieldInfo::FieldType::BINARY;
                }
            }
        }
    } catch (...) {
        // Not base64
    }

    // Check if it's JSON
    try {
        std::istringstream iss(value);
        boost::property_tree::ptree pt;
        boost::property_tree::json_parser::read_json(iss, pt);
        return FieldInfo::FieldType::JSON;
    } catch (...) {
        // Not JSON
    }

    // Default to string
    return FieldInfo::FieldType::STRING;
}

} // namespace detail

// MappingRules implementation

void MappingRules::generate_mappings_from_type(const TypeInfo* type_info, const std::string& parent_path) {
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
            case FieldInfo::FieldType::JSON:
            case FieldInfo::FieldType::DATE_TIME:
            case FieldInfo::FieldType::BINARY:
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

// CSVSerializer implementation

// CSVDeserializer implementation

std::vector<std::string> CSVDeserializer::parse_csv_line(const std::string& line) const {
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
                current_field = boost::trim_copy(current_field);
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
        current_field = boost::trim_copy(current_field);
    }

    fields.push_back(current_field);

    return fields;
}

} // namespace mapping
} // namespace csv