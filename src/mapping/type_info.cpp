#include "csv/mapping/type_info.h"
#include <regex>
#include <cctype>
#include <stdexcept>
#include <algorithm>

namespace csv {
namespace mapping {

// TypeDeducer implementation
FieldInfo::FieldType TypeDeducer::deduce_type(const std::string& value) {
    if (value.empty()) {
        return FieldInfo::FieldType::UNKNOWN;
    }

    // Check for boolean
    if (value == "true" || value == "false" ||
        value == "TRUE" || value == "FALSE" ||
        value == "1" || value == "0") {
        return FieldInfo::FieldType::BOOL;
    }

    // Check for integer
    if (is_integer(value)) {
        return FieldInfo::FieldType::INT;
    }

    // Check for float
    if (is_float(value)) {
        return FieldInfo::FieldType::DOUBLE;
    }

    // Check for date/time
    if (is_date_time(value)) {
        return FieldInfo::FieldType::DATE_TIME;
    }

    // Check for Base64-encoded binary
    if (is_binary(value)) {
        return FieldInfo::FieldType::BINARY;
    }

    // Default to string
    return FieldInfo::FieldType::STRING;
}

bool TypeDeducer::is_integer(const std::string& value) {
    if (value.empty()) {
        return false;
    }

    size_t start = 0;
    if (value[0] == '+' || value[0] == '-') {
        start = 1;
        if (start == value.size()) {
            return false;
        }
    }

    for (size_t i = start; i < value.size(); ++i) {
        if (!std::isdigit(value[i])) {
            return false;
        }
    }

    return true;
}

bool TypeDeducer::is_float(const std::string& value) {
    if (value.empty()) {
        return false;
    }

    size_t start = 0;
    if (value[0] == '+' || value[0] == '-') {
        start = 1;
        if (start == value.size()) {
            return false;
        }
    }

    bool has_dot = false;
    bool has_e = false;

    for (size_t i = start; i < value.size(); ++i) {
        char c = value[i];
        
        if (c == '.') {
            if (has_dot || has_e) {
                return false;
            }
            has_dot = true;
        } else if (c == 'e' || c == 'E') {
            if (has_e || i == start || i == value.size() - 1) {
                return false;
            }
            has_e = true;
            
            // Check for exponent sign
            if (value[i + 1] == '+' || value[i + 1] == '-') {
                ++i;
                if (i == value.size() - 1) {
                    return false;
                }
            }
        } else if (!std::isdigit(c)) {
            return false;
        }
    }

    return has_dot || has_e;
}

bool TypeDeducer::is_date_time(const std::string& value) {
    // Check for ISO 8601 date/time formats
    static const std::regex date_regex(R"(^\d{4}-\d{2}-\d{2}$)");
    static const std::regex time_regex(R"(^\d{2}:\d{2}:\d{2}(\.\d+)?$)");
    static const std::regex datetime_regex(R"(^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(\.\d+)?(Z|[+-]\d{2}:\d{2})?$)");
    static const std::regex date_time_regex(R"(^\d{4}-\d{2}-\d{2}\s+\d{2}:\d{2}:\d{2}(\.\d+)?$)");

    return std::regex_match(value, date_regex) ||
           std::regex_match(value, time_regex) ||
           std::regex_match(value, datetime_regex) ||
           std::regex_match(value, date_time_regex);
}

bool TypeDeducer::is_binary(const std::string& value) {
    // Check if the value is a valid Base64 encoded string
    if (value.empty() || value.size() % 4 != 0) {
        return false;
    }

    static const std::regex base64_regex(R"(^[A-Za-z0-9+/]*={0,2}$)");
    return std::regex_match(value, base64_regex);
}

// Base64 implementation
static const std::string base64_chars = 
             "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
             "abcdefghijklmnopqrstuvwxyz"
             "0123456789+/";

std::string Base64::encode(const void* data, size_t size) {
    const uint8_t* bytes_to_encode = static_cast<const uint8_t*>(data);
    std::string ret;
    int i = 0;
    int j = 0;
    uint8_t char_array_3[3];
    uint8_t char_array_4[4];

    while (size--) {
        char_array_3[i++] = *(bytes_to_encode++);
        if (i == 3) {
            char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
            char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
            char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);
            char_array_4[3] = char_array_3[2] & 0x3f;

            for (i = 0; (i <4) ; i++)
                ret += base64_chars[char_array_4[i]];
            i = 0;
        }
    }

    if (i) {
        for (j = i; j < 3; j++)
            char_array_3[j] = '\0';

        char_array_4[0] = (char_array_3[0] & 0xfc) >> 2;
        char_array_4[1] = ((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4);
        char_array_4[2] = ((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6);

        for (j = 0; (j < i + 1); j++)
            ret += base64_chars[char_array_4[j]];

        while ((i++ < 3))
            ret += '=';
    }

    return ret;
}

std::vector<uint8_t> Base64::decode(const std::string& encoded_string) {
    size_t in_len = encoded_string.size();
    size_t i = 0;
    size_t j = 0;
    int in_ = 0;
    uint8_t char_array_4[4], char_array_3[3];
    std::vector<uint8_t> ret;

    while (in_len-- && ( encoded_string[in_] != '=') && std::isalnum(encoded_string[in_]) || encoded_string[in_] == '+' || encoded_string[in_] == '/') {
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

        for (j = 0; (j < i - 1); j++)
            ret.push_back(char_array_3[j]);
    }

    return ret;
}

// Field registration implementations
namespace detail {

// Helper function to get field name from a member pointer
template <typename Struct, typename Field>
std::string get_field_name(Field Struct::* /*field_ptr*/) {
    // This is a simplified implementation
    // In a real-world scenario, we would use a macro to get the actual field name
    return "unknown_field";
}

// Field serializer/deserializer templates
template <typename T>
std::string serialize_field(const T& value) {
    return std::to_string(value);
}

std::string serialize_field(const std::string& value) {
    return value;
}

std::string serialize_field(const char* value) {
    return value ? value : "";
}

std::string serialize_field(bool value) {
    return value ? "true" : "false";
}

std::string serialize_field(const std::chrono::system_clock::time_point& tp) {
    auto time_t = std::chrono::system_clock::to_time_t(tp);
    std::tm tm = *std::gmtime(&time_t);
    char buffer[20];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

std::string serialize_field(const std::vector<uint8_t>& binary) {
    return Base64::encode(binary.data(), binary.size());
}

// Specialization for vectors
template <typename T>
std::string serialize_field(const std::vector<T>& vec) {
    std::string result;
    for (const auto& elem : vec) {
        if (!result.empty()) {
            result += ",";
        }
        result += serialize_field(elem);
    }
    return "[" + result + "]";
}

// Specialization for maps
template <typename Key, typename Value>
std::string serialize_field(const std::map<Key, Value>& map) {
    std::string result;
    for (const auto& pair : map) {
        if (!result.empty()) {
            result += ",";
        }
        result += "{\"" + serialize_field(pair.first) + "\":\"" + serialize_field(pair.second) + "\"}";
    }
    return "{" + result + "}";
}

// Field deserializer templates
template <typename T>
void deserialize_field(const std::string& value, T& result) {
    result = std::stoi(value);
}

template <>
void deserialize_field(const std::string& value, std::string& result) {
    result = value;
}

template <>
void deserialize_field(const std::string& value, bool& result) {
    result = (value == "true" || value == "TRUE" || value == "1");
}

template <>
void deserialize_field(const std::string& value, double& result) {
    result = std::stod(value);
}

template <>
void deserialize_field(const std::string& value, float& result) {
    result = std::stof(value);
}

template <>
void deserialize_field(const std::string& value, std::chrono::system_clock::time_point& result) {
    // Parse ISO 8601 date/time
    std::tm tm = {};
    std::istringstream ss(value);
    ss >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
    if (ss.fail()) {
        ss.clear();
        ss >> std::get_time(&tm, "%Y-%m-%d %H:%M:%S");
    }
    if (!ss.fail()) {
        result = std::chrono::system_clock::from_time_t(std::mktime(&tm));
    }
}

template <>
void deserialize_field(const std::string& value, std::vector<uint8_t>& result) {
    result = Base64::decode(value);
}

} // namespace detail

} // namespace mapping
} // namespace csv