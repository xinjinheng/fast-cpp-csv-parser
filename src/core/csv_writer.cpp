#include "csv/core/csv_writer.h"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace csv {

CSVWriter::CSVWriter(const std::string& filename, const Options& options)
    : file_stream_(std::make_unique<std::ofstream>(filename, std::ios::out | std::ios::binary)),
      stream_(*file_stream_),
      options_(options),
      header_written_(false),
      first_field_in_row_(true) {
    if (!file_stream_->is_open()) {
        throw std::runtime_error("Failed to open file: " + filename);
    }
}

CSVWriter::CSVWriter(const char* filename, const Options& options)
    : CSVWriter(std::string(filename), options) {
}

CSVWriter::CSVWriter(std::ostream& stream, const Options& options)
    : file_stream_(nullptr),
      stream_(stream),
      options_(options),
      header_written_(false),
      first_field_in_row_(true) {
}

CSVWriter::~CSVWriter() {
    if (file_stream_ && file_stream_->is_open()) {
        file_stream_->close();
    }
}

void CSVWriter::write_field(const std::string& field) {
    if (!first_field_in_row_) {
        stream_ << options_.delimiter;
    }
    
    std::string processed_field = field;
    
    if (options_.trim_fields) {
        // Trim whitespace from beginning and end
        auto start = processed_field.find_first_not_of(" \t");
        auto end = processed_field.find_last_not_of(" \t");
        if (start != std::string::npos && end != std::string::npos) {
            processed_field = processed_field.substr(start, end - start + 1);
        } else {
            processed_field.clear();
        }
    }
    
    if (processed_field.empty() && options_.null_value != "") {
        processed_field = options_.null_value;
    }
    
    if (options_.escape_special_chars) {
        processed_field = escape_field(processed_field);
    }
    
    if (needs_quoting(processed_field)) {
        stream_ << options_.quote_char << processed_field << options_.quote_char;
    } else {
        stream_ << processed_field;
    }
    
    first_field_in_row_ = false;
}

std::string CSVWriter::escape_field(const std::string& field) const {
    std::string escaped_field;
    escaped_field.reserve(field.size() * 2);
    
    for (char c : field) {
        if (c == options_.quote_char) {
            // Escape quote with another quote
            escaped_field += options_.quote_char;
            escaped_field += options_.quote_char;
        } else if (options_.escape_special_chars && c == '\n') {
            escaped_field += "\\n";
        } else if (options_.escape_special_chars && c == '\r') {
            escaped_field += "\\r";
        } else if (options_.escape_special_chars && c == '\t') {
            escaped_field += "\\t";
        } else {
            escaped_field += c;
        }
    }
    
    return escaped_field;
}

bool CSVWriter::needs_quoting(const std::string& field) const {
    switch (options_.quote_mode) {
        case QuoteMode::NEVER:
            return false;
        
        case QuoteMode::ALL:
            return true;
        
        case QuoteMode::MINIMAL:
            // Quote if field contains delimiter, quote char, newline, or is empty
            return field.empty() ||
                   field.find(options_.delimiter) != std::string::npos ||
                   field.find(options_.quote_char) != std::string::npos ||
                   field.find('\n') != std::string::npos ||
                   field.find('\r') != std::string::npos;
        
        case QuoteMode::NONNUMERIC:
            // Quote if field is not numeric
            return !is_numeric(field);
        
        default:
            return false;
    }
}

bool CSVWriter::is_numeric(const std::string& field) const {
    if (field.empty()) {
        return false;
    }
    
    size_t i = 0;
    if (field[0] == '+' || field[0] == '-') {
        i = 1;
        if (i == field.size()) {
            return false;
        }
    }
    
    bool has_decimal = false;
    bool has_digit = false;
    
    for (; i < field.size(); ++i) {
        char c = field[i];
        
        if (std::isdigit(c)) {
            has_digit = true;
        } else if (c == '.' || c == ',') {
            if (has_decimal) {
                return false; // Multiple decimal points
            }
            has_decimal = true;
        } else if (c == 'e' || c == 'E') {
            // Scientific notation
            if (!has_digit) {
                return false; // No digits before exponent
            }
            
            ++i;
            if (i == field.size()) {
                return false; // Exponent is empty
            }
            
            if (field[i] == '+' || field[i] == '-') {
                ++i;
                if (i == field.size()) {
                    return false; // Exponent sign without digits
                }
            }
            
            while (i < field.size() && std::isdigit(field[i])) {
                ++i;
            }
            
            if (i != field.size()) {
                return false; // Invalid characters after exponent
            }
            
            return true;
        } else {
            return false; // Invalid character
        }
    }
    
    return has_digit; // Must have at least one digit
}

void CSVWriter::write_line_ending() {
    switch (options_.line_ending) {
        case LineEnding::LF:
            stream_ << '\n';
            break;
        case LineEnding::CRLF:
            stream_ << "\r\n";
            break;
        case LineEnding::CR:
            stream_ << '\r';
            break;
        default:
            stream_ << '\n';
            break;
    }
}

void CSVWriter::flush() {
    stream_.flush();
}

bool CSVWriter::is_good() const {
    return stream_.good();
}

std::ostream& CSVWriter::get_stream() {
    return stream_;
}

void CSVWriter::write_header(const std::vector<std::string>& header) {
    if (header_written_) {
        throw std::runtime_error("Header has already been written");
    }
    
    first_field_in_row_ = true;
    for (const auto& field : header) {
        write_field(field);
    }
    write_line_ending();
    header_written_ = true;
}

} // namespace csv