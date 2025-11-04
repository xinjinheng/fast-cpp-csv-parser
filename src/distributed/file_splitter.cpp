#include "csv/distributed/file_splitter.h"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <algorithm>
#include <boost/filesystem.hpp>

namespace csv {
namespace distributed {

FileSplitter::FileSplitter(const std::string& input_file, const SplitOptions& options)
    : input_file_(input_file), options_(options), file_size_(0), header_length_(0) {
    // Check if input file exists
    if (!boost::filesystem::exists(input_file_)) {
        throw FileSplitterException("Input file does not exist: " + input_file_);
    }

    // Get file size
    file_size_ = boost::filesystem::file_size(input_file_);

    // Read header if needed
    if (options_.keep_header) {
        read_header();
    }

    // Create output directory if it doesn't exist
    if (!options_.output_dir.empty() && !boost::filesystem::exists(options_.output_dir)) {
        boost::filesystem::create_directories(options_.output_dir);
    }
}

void FileSplitter::read_header() {
    std::ifstream file(input_file_, std::ios::in);
    if (!file.is_open()) {
        throw FileSplitterException("Failed to open input file: " + input_file_);
    }

    std::getline(file, header_);
    header_length_ = file.tellg();

    // Check if header is empty
    if (header_.empty()) {
        throw FileSplitterException("Input file has empty header");
    }

    // Check for UTF-8 BOM
    if (header_.size() >= 3 && header_[0] == '\xEF' && header_[1] == '\xBB' && header_[2] == '\xBF') {
        header_ = header_.substr(3);
        header_length_ -= 3;
    }

    file.close();
}

FileSplitter::SplitResult FileSplitter::split() {
    SplitResult result;

    if (file_size_ == 0) {
        throw FileSplitterException("Input file is empty");
    }

    std::ifstream file(input_file_, std::ios::in | std::ios::binary);
    if (!file.is_open()) {
        throw FileSplitterException("Failed to open input file: " + input_file_);
    }

    // If file is smaller than chunk size, create a single chunk
    if (file_size_ <= options_.chunk_size) {
        std::string data(file_size_, '\0');
        file.read(&data[0], file_size_);
        std::string chunk_file = write_chunk(data, 0);
        result.chunk_files.push_back(chunk_file);
        result.total_chunks = 1;
        result.total_lines = count_lines();
        result.header_lines = options_.keep_header ? 1 : 0;
        return result;
    }

    // Skip header if already read
    if (options_.keep_header) {
        file.seekg(header_length_);
    }

    size_t current_pos = file.tellg();
    size_t chunk_number = 0;

    while (current_pos < file_size_ && (options_.max_chunks == 0 || chunk_number < options_.max_chunks)) {
        size_t remaining_size = file_size_ - current_pos;
        size_t desired_chunk_size = std::min(options_.chunk_size, remaining_size);
        size_t split_pos = find_split_point(file, current_pos, desired_chunk_size);

        if (split_pos <= current_pos) {
            // Can't find a valid split point, take the rest of the file
            split_pos = file_size_;
        }

        size_t chunk_size = split_pos - current_pos;
        std::string data(chunk_size, '\0');
        file.read(&data[0], chunk_size);

        std::string chunk_file = write_chunk(data, chunk_number);
        result.chunk_files.push_back(chunk_file);

        current_pos = split_pos;
        chunk_number++;
    }

    result.total_chunks = chunk_number;
    result.total_lines = count_lines();
    result.header_lines = options_.keep_header ? 1 : 0;

    file.close();
    return result;
}

size_t FileSplitter::find_split_point(std::ifstream& file, size_t start_pos, size_t max_size) const {
    size_t desired_end = start_pos + max_size;
    if (desired_end >= file_size_) {
        return file_size_;
    }

    // Read a buffer around the desired end position to find a valid split point
    const int buffer_size = 4096;
    size_t buffer_start = std::max(start_pos, desired_end - buffer_size / 2);
    size_t buffer_end = std::min(desired_end + buffer_size / 2, file_size_);
    size_t actual_buffer_size = buffer_end - buffer_start;

    std::string buffer(actual_buffer_size, '\0');
    file.seekg(buffer_start);
    file.read(&buffer[0], actual_buffer_size);

    // Find the last line terminator before desired_end that's not inside quotes
    size_t pos = desired_end - buffer_start;
    bool inside_quotes = is_inside_quotes(buffer, pos);

    // If we're inside quotes, move forward to find the closing quote
    if (inside_quotes) {
        while (pos < buffer.size() && inside_quotes) {
            if (buffer[pos] == '"') {
                inside_quotes = !inside_quotes;
            }
            pos++;
        }
        
        // Find the next line terminator after the closing quote
        while (pos < buffer.size() && !is_line_terminator(buffer[pos])) {
            pos++;
        }
    } else {
        // Move backward to find the last line terminator
        while (pos > 0 && !is_line_terminator(buffer[pos])) {
            pos--;
        }
    }

    if (pos == 0 && !is_line_terminator(buffer[pos])) {
        // Can't find a line terminator in the buffer, use desired end
        return desired_end;
    }

    return buffer_start + pos + 1; // +1 to include the line terminator
}

std::string FileSplitter::write_chunk(const std::string& data, size_t chunk_number) const {
    std::ostringstream chunk_name;
    chunk_name << options_.output_dir << "/" << options_.file_prefix 
               << std::setw(4) << std::setfill('0') << chunk_number << ".csv";

    std::string chunk_file = chunk_name.str();
    std::ofstream out_file(chunk_file, std::ios::out | std::ios::binary);

    if (!out_file.is_open()) {
        throw FileSplitterException("Failed to create chunk file: " + chunk_file);
    }

    // Write header if needed
    if (options_.keep_header && !header_.empty()) {
        out_file << header_ << '\n';
    }

    // Write the data
    out_file.write(data.c_str(), data.size());

    out_file.close();
    return chunk_file;
}

bool FileSplitter::is_line_terminator(char c) const {
    return c == '\n' || c == '\r';
}

bool FileSplitter::is_inside_quotes(const std::string& data, size_t pos) const {
    bool inside_quotes = false;
    for (size_t i = 0; i < pos && i < data.size(); ++i) {
        if (data[i] == '"') {
            inside_quotes = !inside_quotes;
        }
    }
    return inside_quotes;
}

size_t FileSplitter::get_file_size() const {
    return file_size_;
}

size_t FileSplitter::count_lines() const {
    std::ifstream file(input_file_, std::ios::in);
    if (!file.is_open()) {
        throw FileSplitterException("Failed to open input file: " + input_file_);
    }

    size_t line_count = 0;
    std::string line;

    while (std::getline(file, line)) {
        line_count++;
    }

    file.close();
    return line_count;
}

} // namespace distributed
} // namespace csv