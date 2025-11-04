#ifndef CSV_WRITER_H
#define CSV_WRITER_H

#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace csv {

class CSVWriter {
public:
    enum class QuoteMode {
        NEVER,          // Never quote fields
        ALL,            // Quote all fields
        MINIMAL,        // Quote only when necessary
        NONNUMERIC      // Quote non-numeric fields
    };

    enum class LineEnding {
        LF,             // Unix-style line endings (
)
        CRLF,           // Windows-style line endings (
)
        CR              // Mac-style line endings ()
    };

    struct Options {
        char delimiter = ',';
        char quote_char = '"';
        QuoteMode quote_mode = QuoteMode::MINIMAL;
        LineEnding line_ending = LineEnding::LF;
        bool trim_fields = false;
        bool escape_special_chars = true;
        std::string null_value = "";
    };

    CSVWriter() = delete;
    CSVWriter(const CSVWriter&) = delete;
    CSVWriter& operator=(const CSVWriter&) = delete;

    // Constructors for writing to files
    explicit CSVWriter(const std::string& filename, const Options& options = Options());
    explicit CSVWriter(const char* filename, const Options& options = Options());

    // Constructor for writing to an output stream
    explicit CSVWriter(std::ostream& stream, const Options& options = Options());

    ~CSVWriter();

    // Write a single row of data
    template <typename... Args>
    void write_row(const Args&... args);

    // Write a vector as a row
    template <typename T>
    void write_row(const std::vector<T>& row);

    // Write multiple rows at once
    template <typename T>
    void write_rows(const std::vector<std::vector<T>>& rows);

    // Write header row
    template <typename... Args>
    void write_header(const Args&... args);

    // Write header from vector
    void write_header(const std::vector<std::string>& header);

    // Flush the writer
    void flush();

    // Check if the writer is in a good state
    bool is_good() const;

    // Get the underlying stream
    std::ostream& get_stream();

private:
    std::unique_ptr<std::ofstream> file_stream_;
    std::ostream& stream_;
    Options options_;
    bool header_written_;
    bool first_field_in_row_;

    // Write a single field
    void write_field(const std::string& field);

    // Write a field with proper quoting and escaping
    std::string escape_field(const std::string& field) const;

    // Check if a field needs to be quoted
    bool needs_quoting(const std::string& field) const;

    // Check if a field is numeric
    bool is_numeric(const std::string& field) const;

    // Write line ending
    void write_line_ending();

    // Convert value to string
    template <typename T>
    std::string to_string(const T& value) const;

    // Specialization for string
    template <>
    std::string to_string(const std::string& value) const;

    // Specialization for const char*
    template <>
    std::string to_string(const char* value) const;

    // Specialization for bool
    template <>
    std::string to_string(const bool& value) const;
};

// Template implementations

template <typename... Args>
void CSVWriter::write_row(const Args&... args) {
    first_field_in_row_ = true;
    (write_field(to_string(args)), ...);
    write_line_ending();
}

template <typename T>
void CSVWriter::write_row(const std::vector<T>& row) {
    first_field_in_row_ = true;
    for (const auto& field : row) {
        write_field(to_string(field));
    }
    write_line_ending();
}

template <typename T>
void CSVWriter::write_rows(const std::vector<std::vector<T>>& rows) {
    for (const auto& row : rows) {
        write_row(row);
    }
}

template <typename... Args>
void CSVWriter::write_header(const Args&... args) {
    if (header_written_) {
        throw std::runtime_error("Header has already been written");
    }
    
    first_field_in_row_ = true;
    (write_field(to_string(args)), ...);
    write_line_ending();
    header_written_ = true;
}

template <typename T>
std::string CSVWriter::to_string(const T& value) const {
    std::ostringstream oss;
    oss << value;
    return oss.str();
}

template <>
std::string CSVWriter::to_string(const std::string& value) const {
    return value;
}

template <>
std::string CSVWriter::to_string(const char* value) const {
    return std::string(value);
}

template <>
std::string CSVWriter::to_string(const bool& value) const {
    return value ? "true" : "false";
}

} // namespace csv

#endif // CSV_WRITER_H