#ifndef CSV_READER_H
#define CSV_READER_H

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <utility>
#include <vector>
#include <memory>
#include <fstream>
#include <iostream>
#include <boost/filesystem.hpp>

namespace csv {
namespace error {
struct base : std::exception {
  virtual void format_error_message() const = 0;

  const char *what() const noexcept override {
    format_error_message();
    return error_message_buffer;
  }

  mutable char error_message_buffer[2048];
};

const int max_file_name_length = 1024;

struct with_file_name {
  with_file_name() { std::memset(file_name, 0, sizeof(file_name)); }

  void set_file_name(const char *file_name) {
    if (file_name != nullptr) {
      strncpy(this->file_name, file_name, sizeof(this->file_name));
      this->file_name[sizeof(this->file_name) - 1] = '\0';
    } else {
      this->file_name[0] = '\0';
    }
  }

  char file_name[max_file_name_length + 1];
};

struct with_file_line {
  with_file_line() { file_line = -1; }

  void set_file_line(int file_line) { this->file_line = file_line; }

  int file_line;
};

struct with_errno {
  with_errno() { errno_value = 0; }

  void set_errno(int errno_value) { this->errno_value = errno_value; }

  int errno_value;
};

struct can_not_open_file : base, with_file_name, with_errno {
  void format_error_message() const override {
    if (errno_value != 0)
      std::snprintf(error_message_buffer, sizeof(error_message_buffer),
                    "Can not open file \"%s\" because \"%s\".", file_name,
                    std::strerror(errno_value));
    else
      std::snprintf(error_message_buffer, sizeof(error_message_buffer),
                    "Can not open file \"%s\".", file_name);
  }
};

struct line_length_limit_exceeded : base, with_file_name, with_file_line {
  void format_error_message() const override {
    std::snprintf(
        error_message_buffer, sizeof(error_message_buffer),
        "Line number %d in file \"%s\" exceeds the maximum length of 2^24-1.",
        file_line, file_name);
  }
};

struct escaped_string_not_closed : base, with_file_name, with_file_line {
  void format_error_message() const override {
    std::snprintf(error_message_buffer, sizeof(error_message_buffer),
                  "Escaped string was not closed in line %d in file \"%s\".",
                  file_line, file_name);
  }
};
} // namespace error

class ByteSourceBase {
public:
  virtual int read(char *buffer, int size) = 0;
  virtual ~ByteSourceBase() {}
};

namespace detail {

class OwningStdIOByteSourceBase : public ByteSourceBase {
public:
  explicit OwningStdIOByteSourceBase(FILE *file) : file(file) {
    std::setvbuf(file, 0, _IONBF, 0);
  }

  int read(char *buffer, int size) override {
    return std::fread(buffer, 1, size, file);
  }

  ~OwningStdIOByteSourceBase() override {
    std::fclose(file);
  }

private:
  FILE *file;
};

class NonOwningIStreamByteSource : public ByteSourceBase {
public:
  explicit NonOwningIStreamByteSource(std::istream &in) : in(in) {}

  int read(char *buffer, int size) override {
    in.read(buffer, size);
    return in.gcount();
  }

  ~NonOwningIStreamByteSource() override {}

private:
  std::istream &in;
};

class NonOwningStringByteSource : public ByteSourceBase {
public:
  NonOwningStringByteSource(const char *str, long long size)
      : str(str), remaining_byte_count(size) {}

  int read(char *buffer, int desired_byte_count) override {
    int to_copy_byte_count = desired_byte_count;
    if (remaining_byte_count < to_copy_byte_count)
      to_copy_byte_count = remaining_byte_count;
    std::memcpy(buffer, str, to_copy_byte_count);
    remaining_byte_count -= to_copy_byte_count;
    str += to_copy_byte_count;
    return to_copy_byte_count;
  }

  ~NonOwningStringByteSource() override {}

private:
  const char *str;
  long long remaining_byte_count;
};

} // namespace detail

class LineReader {
private:
  static const int block_len = 1 << 20;
  std::unique_ptr<char[]> buffer;
  std::unique_ptr<ByteSourceBase> byte_source;
  int data_begin;
  int data_end;
  bool eof_reached;

  char file_name[error::max_file_name_length + 1];
  unsigned file_line;

  static std::unique_ptr<ByteSourceBase> open_file(const char *file_name) {
    FILE *file = std::fopen(file_name, "rb");
    if (file == 0) {
      int x = errno;
      error::can_not_open_file err;
      err.set_errno(x);
      err.set_file_name(file_name);
      throw err;
    }
    return std::unique_ptr<ByteSourceBase>(
        new detail::OwningStdIOByteSourceBase(file));
  }

  void init(std::unique_ptr<ByteSourceBase> arg_byte_source) {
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

public:
  LineReader() = delete;
  LineReader(const LineReader &) = delete;
  LineReader &operator=(const LineReader &) = delete;

  explicit LineReader(const char *file_name) {
    set_file_name(file_name);
    init(open_file(file_name));
  }

  explicit LineReader(const std::string &file_name) {
    set_file_name(file_name.c_str());
    init(open_file(file_name.c_str()));
  }

  LineReader(const char *file_name, std::istream &in) {
    set_file_name(file_name);
    init(std::unique_ptr<ByteSourceBase>(
        new detail::NonOwningIStreamByteSource(in)));
  }

  LineReader(const std::string &file_name, std::istream &in) {
    set_file_name(file_name.c_str());
    init(std::unique_ptr<ByteSourceBase>(
        new detail::NonOwningIStreamByteSource(in)));
  }

  void set_file_name(const std::string &file_name) {
    set_file_name(file_name.c_str());
  }

  void set_file_name(const char *file_name) {
    if (file_name != nullptr) {
      strncpy(this->file_name, file_name, sizeof(this->file_name) - 1);
      this->file_name[sizeof(this->file_name) - 1] = '\0';
    } else {
      this->file_name[0] = '\0';
    }
  }

  const char *get_truncated_file_name() const {
    return file_name;
  }

  void set_file_line(unsigned file_line) {
    this->file_line = file_line;
  }

  unsigned get_file_line() const {
    return file_line;
  }

  char *next_line() {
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
};

using ignore_column = unsigned int;
static const ignore_column ignore_no_column = 0;
static const ignore_column ignore_extra_column = 1;
static const ignore_column ignore_missing_column = 2;

template <char... trim_char_list> struct trim_chars {
private:
  constexpr static bool is_trim_char(char) { return false; }

  template <class... OtherTrimChars>
  constexpr static bool is_trim_char(char c, char trim_char,
                                     OtherTrimChars... other_trim_chars) {
    return c == trim_char || is_trim_char(c, other_trim_chars...);
  }

public:
  static void trim(char *&str_begin, char *&str_end) {
    while (str_begin != str_end && is_trim_char(*str_begin, trim_char_list...))
      ++str_begin;
    while (str_begin != str_end &&
           is_trim_char(*(str_end - 1), trim_char_list...))
      --str_end;
    *str_end = '\0';
  }
};

struct no_comment {
  static bool is_comment(const char *) { return false; }
};

template <char... comment_start_char_list> struct single_line_comment {
private:
  constexpr static bool is_comment_start_char(char) { return false; }

  template <class... OtherCommentStartChars>
  constexpr static bool
  is_comment_start_char(char c, char comment_start_char,
                        OtherCommentStartChars... other_comment_start_chars) {
    return c == comment_start_char ||
           is_comment_start_char(c, other_comment_start_chars...);
  }

public:
  static bool is_comment(const char *line) {
    return is_comment_start_char(*line, comment_start_char_list...);
  }
};

template <char sep> struct no_quote_escape {
  static const char *find_next_column_end(const char *col_begin) {
    while (*col_begin != sep && *col_begin != '\0')
      ++col_begin;
    return col_begin;
  }

  static void unescape(char *&, char *&) {}
};

template <char sep, char quote> struct double_quote_escape {
  static const char *find_next_column_end(const char *col_begin) {
    while (*col_begin != sep && *col_begin != '\0')
      if (*col_begin != quote)
        ++col_begin;
      else {
        do {
          ++col_begin;
          while (*col_begin != quote) {
            if (*col_begin == '\0')
              throw error::escaped_string_not_closed();
            ++col_begin;
          }
          ++col_begin;
        } while (*col_begin == quote);
      }
    return col_begin;
  }

  static void unescape(char *&col_begin, char *&col_end) {
    if (col_end - col_begin >= 2) {
      if (*col_begin == quote && *(col_end - 1) == quote) {
        ++col_begin;
        --col_end;
        char *out = col_begin;
        for (char *in = col_begin; in != col_end; ++in) {
          if (*in == quote && (in + 1) != col_end && *(in + 1) == quote) {
            ++in;
          }
          *out = *in;
          ++out;
        }
        col_end = out;
        *col_end = '\0';
      }
    }
  }
};

template <class trim_policy = trim_chars<' ', '	'>,
          class quote_policy = double_quote_escape<',', '"'>,
          class comment_policy = no_comment>
class CSVReader {
private:
  LineReader in;

  std::vector<char*> row;
  std::vector<std::string> column_names;

  std::vector<int> col_order;

  template <class... ColNames>
  void set_column_names(std::string s, ColNames... cols) {
    column_names[column_count - sizeof...(ColNames) - 1] = std::move(s);
    set_column_names(std::forward<ColNames>(cols)...);
  }

  void set_column_names() {}
  
  // New method to get column names
  const std::vector<std::string>& get_column_names() const {
    return column_names;
  }
  
  // New method to get column count
  size_t get_column_count() const {
    return column_names.size();
  }

public:
  CSVReader() = delete;
  CSVReader(const CSVReader &) = delete;
  CSVReader &operator=(const CSVReader &) = delete;

  template <class... Args>
  explicit CSVReader(Args &&... args) : in(std::forward<Args>(args)...) {
  }

  char *next_line() {
    return in.next_line();
  }

  template <class... ColNames>
  void read_header(ignore_column ignore_policy, ColNames... cols) {
    try {
      set_column_names(std::forward<ColNames>(cols)...);

      char *line;
      do {
        line = in.next_line();
        if (!line)
          throw error::header_missing();
      } while (comment_policy::is_comment(line));

      // Parse header line and determine column count
      std::vector<std::string> headers;
      detail::parse_header_line<0, trim_policy, quote_policy>(
          line, col_order, headers, ignore_policy);
      
      // Update column names and row size
      column_names = std::move(headers);
      row.resize(column_names.size(), nullptr);
      col_order.resize(column_names.size());
      
      // If no column names were provided, use default names
      if (column_names.empty()) {
        for (unsigned i = 0; i < column_names.size(); ++i) {
          column_names[i] = "col" + std::to_string(i + 1);
        }
      }
    } catch (error::with_file_name &err) {
      err.set_file_name(in.get_truncated_file_name());
      throw;
    }
  }

  template <class... ColType> bool read_row(ColType &... cols) {
    static_assert(sizeof...(ColType) > 0,
                  "Must provide at least one column to read");
    
    try {
      char *line;
      do {
        line = in.next_line();
        if (!line)
          return false;
      } while (comment_policy::is_comment(line));

      // If this is the first row and we don't have column names yet,
      // determine the column count from the row
      if (column_names.empty()) {
        std::vector<char*> temp_row;
        detail::parse_line<trim_policy, quote_policy>(line, temp_row);
        column_names.resize(temp_row.size());
        row.resize(temp_row.size(), nullptr);
        col_order.resize(temp_row.size());
        
        for (unsigned i = 0; i < column_names.size(); ++i) {
          column_names[i] = "col" + std::to_string(i + 1);
          col_order[i] = i;
        }
        
        // Parse the line again with the correct row size
        detail::parse_line<trim_policy, quote_policy>(line, row, col_order);
      } else {
        detail::parse_line<trim_policy, quote_policy>(line, row, col_order);
      }

      parse_helper(0, cols...);
    } catch (error::with_file_name &err) {
      err.set_file_name(in.get_truncated_file_name());
      throw;
    } catch (error::with_file_line &err) {
      err.set_file_line(in.get_file_line());
      throw;
    }

    return true;
  }

private:
  void parse_helper(std::size_t) {}

  template <class T, class... ColType>
  void parse_helper(std::size_t r, T &t, ColType &... cols) {
    if (row[r]) {
      try {
        try {
          detail::parse(row[r], t);
        } catch (error::with_column_content &err) {
          err.set_column_content(row[r]);
          throw;
        }
      } catch (error::with_column_name &err) {
        err.set_column_name(column_names[r].c_str());
        throw;
      }
    }
    parse_helper(r + 1, cols...);
  }
};

namespace detail {

template <class quote_policy>
void chop_next_column(char *&line, char *&col_begin, char *&col_end) {
  assert(line != nullptr);

  col_begin = line;
  col_end = col_begin + (quote_policy::find_next_column_end(col_begin) - col_begin);

  if (*col_end == '\0') {
    line = nullptr;
  } else {
    *col_end = '\0';
    line = col_end + 1;
  }
}

template <class trim_policy, class quote_policy>
void parse_line(char *line, char **sorted_col,
                const std::vector<int> &col_order) {
  for (int i : col_order) {
    if (line == nullptr)
      throw ::csv::error::too_few_columns();
    char *col_begin, *col_end;
    chop_next_column<quote_policy>(line, col_begin, col_end);

    if (i != -1) {
      trim_policy::trim(col_begin, col_end);
      quote_policy::unescape(col_begin, col_end);

      sorted_col[i] = col_begin;
    }
  }
  if (line != nullptr)
    throw ::csv::error::too_many_columns();
}

template <unsigned column_count, class trim_policy, class quote_policy>
void parse_header_line(char *line, std::vector<int> &col_order,
                       const std::string *col_name,
                       ignore_column ignore_policy) {
  col_order.clear();

  bool found[column_count];
  std::fill(found, found + column_count, false);
  while (line) {
    char *col_begin, *col_end;
    chop_next_column<quote_policy>(line, col_begin, col_end);

    trim_policy::trim(col_begin, col_end);
    quote_policy::unescape(col_begin, col_end);

    for (unsigned i = 0; i < column_count; ++i)
      if (std::string(col_begin) == col_name[i]) {
        if (found[i]) {
          error::duplicated_column_in_header err;
          err.set_column_name(col_begin);
          throw err;
        }
        found[i] = true;
        col_order.push_back(i);
        col_begin = 0;
        break;
      }
    if (col_begin) {
      if (ignore_policy & ::csv::ignore_extra_column)
        col_order.push_back(-1);
      else {
        error::extra_column_in_header err;
        err.set_column_name(col_begin);
        throw err;
      }
    }
  }
  if (!(ignore_policy & ::csv::ignore_missing_column)) {
    for (unsigned i = 0; i < column_count; ++i) {
      if (!found[i]) {
        error::missing_column_in_header err;
        err.set_column_name(col_name[i].c_str());
        throw err;
      }
    }
  }
}

template <class T> void parse(char *col, T &x) {
  static_assert(sizeof(T) != sizeof(T),
                "Can not parse this type. Only builtin integrals, floats, "
                "char, char*, const char* and std::string are supported");
}

template <> void parse(char *col, std::string &x) {
  x = col;
}

template <> void parse(char *col, char *&x) {
  x = col;
}

template <> void parse(char *col, const char *&x) {
  x = col;
}

template <> void parse(char *col, char &x) {
  if (!*col)
    throw error::invalid_single_character();
  x = *col;
  ++col;
  if (*col)
    throw error::invalid_single_character();
}

// Integer parsing
template <class T>
void parse_unsigned_integer(const char *col, T &x) {
  x = 0;
  while (*col != '\0') {
    if ('0' <= *col && *col <= '9') {
      T y = *col - '0';
      if (x > ((std::numeric_limits<T>::max)() - y) / 10) {
        throw error::integer_overflow();
      }
      x = 10 * x + y;
    } else
      throw error::no_digit();
    ++col;
  }
}

template <> void parse(char *col, unsigned char &x) {
  parse_unsigned_integer(col, x);
}

template <> void parse(char *col, unsigned short &x) {
  parse_unsigned_integer(col, x);
}

template <> void parse(char *col, unsigned int &x) {
  parse_unsigned_integer(col, x);
}

template <> void parse(char *col, unsigned long &x) {
  parse_unsigned_integer(col, x);
}

template <> void parse(char *col, unsigned long long &x) {
  parse_unsigned_integer(col, x);
}

template <class T>
void parse_signed_integer(const char *col, T &x) {
  if (*col == '-') {
    ++col;

    x = 0;
    while (*col != '\0') {
      if ('0' <= *col && *col <= '9') {
        T y = *col - '0';
        if (x < ((std::numeric_limits<T>::min)() + y) / 10) {
          throw error::integer_underflow();
        }
        x = 10 * x - y;
      } else
        throw error::no_digit();
      ++col;
    }
    return;
  } else if (*col == '+')
    ++col;
  parse_unsigned_integer(col, x);
}

template <> void parse(char *col, signed char &x) {
  parse_signed_integer(col, x);
}

template <> void parse(char *col, signed short &x) {
  parse_signed_integer(col, x);
}

template <> void parse(char *col, signed int &x) {
  parse_signed_integer(col, x);
}

template <> void parse(char *col, signed long &x) {
  parse_signed_integer(col, x);
}

template <> void parse(char *col, signed long long &x) {
  parse_signed_integer(col, x);
}

// Float parsing
template <class T>
void parse_float(const char *col, T &x) {
  bool is_neg = false;
  if (*col == '-') {
    is_neg = true;
    ++col;
  } else if (*col == '+')
    ++col;

  x = 0;
  while ('0' <= *col && *col <= '9') {
    int y = *col - '0';
    x *= 10;
    x += y;
    ++col;
  }

  if (*col == '.' || *col == ',') {
    ++col;
    T pos = 1;
    while ('0' <= *col && *col <= '9') {
      pos /= 10;
      int y = *col - '0';
      ++col;
      x += y * pos;
    }
  }

  if (*col == 'e' || *col == 'E') {
    ++col;
    int e;

    parse_signed_integer(col, e);

    if (e != 0) {
      T base;
      if (e < 0) {
        base = T(0.1);
        e = -e;
      } else {
        base = T(10);
      }

      while (e != 1) {
        if ((e & 1) == 0) {
          base = base * base;
          e >>= 1;
        } else {
          x *= base;
          --e;
        }
      }
      x *= base;
    }
  } else {
    if (*col != '\0')
      throw error::no_digit();
  }

  if (is_neg)
    x = -x;
}

template <> void parse(char *col, float &x) {
  parse_float(col, x);
}

template <> void parse(char *col, double &x) {
  parse_float(col, x);
}

template <> void parse(char *col, long double &x) {
  parse_float(col, x);
}

} // namespace detail

} // namespace csv

#endif // CSV_READER_H