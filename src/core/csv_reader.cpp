#include "csv/core/csv_reader.h"
#include <cassert>
#include <cerrno>

namespace csv {

namespace detail {

int OwningStdIOByteSourceBase::read(char *buffer, int size) {
    return std::fread(buffer, 1, size, file);
}

int NonOwningIStreamByteSource::read(char *buffer, int size) {
    in.read(buffer, size);
    return in.gcount();
}

int NonOwningStringByteSource::read(char *buffer, int desired_byte_count) {
    int to_copy_byte_count = desired_byte_count;
    if (remaining_byte_count < to_copy_byte_count)
        to_copy_byte_count = remaining_byte_count;
    std::memcpy(buffer, str, to_copy_byte_count);
    remaining_byte_count -= to_copy_byte_count;
    str += to_copy_byte_count;
    return to_copy_byte_count;
}

} // namespace detail

void LineReader::init(std::unique_ptr<ByteSourceBase> arg_byte_source) {
    byte_source = std::move(arg_byte_source);
    file_line = 0;
    eof_reached = false;

    buffer = std::unique_ptr<char[]>(new char[3 * block_len]);
    data_begin = 0;
    data_end = byte_source->read(buffer.get(), 2 * block_len);

    if (data_end >= 3 && buffer[0] == '\xEF' && buffer[1] == '\xBB' &&
        buffer[2] == '\xBF')
        data_begin = 3;

    if (data_end < 2 * block_len) {
        eof_reached = true;
    }
}

char *LineReader::next_line() {
    if (data_begin == data_end) {
        if (eof_reached) {
            return nullptr;
        }
        
        // Refill buffer
        std::memcpy(buffer.get(), buffer.get() + block_len, block_len);
        data_begin -= block_len;
        data_end -= block_len;
        
        int bytes_read = byte_source->read(buffer.get() + 2 * block_len, block_len);
        if (bytes_read < block_len) {
            eof_reached = true;
        }
        data_end += bytes_read;
        
        if (data_begin == data_end) {
            return nullptr;
        }
    }

    ++file_line;

    assert(data_begin < data_end);
    assert(data_end <= block_len * 2);

    int line_end = data_begin;
    bool in_quotes = false;
    
    // Smart line ending detection that handles quotes
    while (line_end != data_end) {
        char c = buffer[line_end];
        
        if (c == '"') {
            in_quotes = !in_quotes;
        } else if (c == '\n' && !in_quotes) {
            break;
        }
        
        ++line_end;
    }

    if (line_end - data_begin + 1 > block_len) {
        error::line_length_limit_exceeded err;
        err.set_file_name(file_name);
        err.set_file_line(file_line);
        throw err;
    }

    if (line_end != data_end && buffer[line_end] == '\n') {
        buffer[line_end] = '\0';
    } else {
        ++data_end;
        buffer[line_end] = '\0';
        
        // If we're still in quotes at EOF, throw an error
        if (in_quotes) {
            error::escaped_string_not_closed err;
            err.set_file_name(file_name);
            err.set_file_line(file_line);
            throw err;
        }
    }

    // Handle windows \r\n-line breaks
    if (line_end != data_begin && buffer[line_end - 1] == '\r') {
        buffer[line_end - 1] = '\0';
    }

    char *ret = buffer.get() + data_begin;
    data_begin = line_end + 1;
    return ret;
}

} // namespace csv