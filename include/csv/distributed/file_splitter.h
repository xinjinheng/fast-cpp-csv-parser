#ifndef FILE_SPLITTER_H
#define FILE_SPLITTER_H

#include <string>
#include <vector>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <boost/filesystem.hpp>

namespace csv {
namespace distributed {

class FileSplitter {
public:
    struct SplitOptions {
        size_t chunk_size = 1024 * 1024 * 100; // 100MB default chunk size
        std::string output_dir = "./"; // Output directory for chunks
        std::string file_prefix = "chunk_"; // Prefix for chunk files
        bool keep_header = true; // Include header in each chunk
        size_t max_chunks = 0; // Maximum number of chunks (0 = unlimited)
    };

    struct SplitResult {
        std::vector<std::string> chunk_files; // List of created chunk files
        size_t total_chunks = 0; // Total number of chunks created
        size_t total_lines = 0; // Total number of lines in original file
        size_t header_lines = 0; // Number of header lines
    };

    FileSplitter() = delete;
    FileSplitter(const FileSplitter&) = delete;
    FileSplitter& operator=(const FileSplitter&) = delete;

    // Constructor
    explicit FileSplitter(const std::string& input_file, const SplitOptions& options = SplitOptions());

    // Split the file
    SplitResult split();

    // Get the size of the input file
    size_t get_file_size() const;

    // Get the number of lines in the input file
    size_t count_lines() const;

private:
    std::string input_file_;
    SplitOptions options_;
    size_t file_size_;
    std::string header_;
    size_t header_length_;

    // Read the header from the input file
    void read_header();

    // Find the next valid split point
    size_t find_split_point(std::ifstream& file, size_t start_pos, size_t max_size) const;

    // Write a chunk file
    std::string write_chunk(const std::string& data, size_t chunk_number) const;

    // Check if a character is a line terminator
    bool is_line_terminator(char c) const;

    // Check if we're inside a quoted string
    bool is_inside_quotes(const std::string& data, size_t pos) const;
};

class FileSplitterException : public std::runtime_error {
public:
    explicit FileSplitterException(const std::string& message)
        : std::runtime_error(message) {}
};

} // namespace distributed
} // namespace csv

#endif // FILE_SPLITTER_H