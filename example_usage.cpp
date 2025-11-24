#include "csv.h"
#include <iostream>
#include <vector>
#include <string>

#ifdef CSV_IO_HAS_CURL
#include <curl/curl.h>
#endif

// 示例1：基本文件读取和异常处理
void example_basic_file_read() {
    std::cout << "=== Example 1: Basic File Read ===\n";
    
    try {
        // 创建LineReader对象
        io::LineReader reader("example.csv");
        
        // 读取文件内容
        char *line;
        int line_num = 0;
        while ((line = reader.next_line()) != nullptr) {
            std::cout << "Line " << ++line_num << ": " << line << std::endl;
        }
        
        std::cout << "Successfully read " << line_num << " lines.\n\n";
    } catch (const io::error::can_not_open_file &e) {
        std::cerr << "Error: Could not open file - " << e.what() << std::endl;
    } catch (const io::error::line_length_limit_exceeded &e) {
        std::cerr << "Error: Line too long - " << e.what() << std::endl;
    } catch (const io::error::null_pointer &e) {
        std::cerr << "Error: Null pointer - " << e.what() << std::endl;
    } catch (const io::error::out_of_memory &e) {
        std::cerr << "Error: Out of memory - " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "Error: Unexpected exception - " << e.what() << std::endl;
    }
}

// 示例2：CSVReader的使用
void example_csv_reader() {
    std::cout << "=== Example 2: CSVReader Usage ===\n";
    
    try {
        // 创建CSVReader对象，指定有3列
        io::CSVReader<3> reader("example.csv");
        
        // 设置列名
        reader.read_header(io::ignore_no_column, "Name", "Age", "City");
        
        std::string name;
        int age;
        std::string city;
        int row_num = 0;
        
        // 读取每一行数据
        while (reader.read_row(name, age, city)) {
            std::cout << "Row " << ++row_num << ": Name=" << name << ", Age=" << age << ", City=" << city << std::endl;
        }
        
        std::cout << "Successfully read " << row_num << " rows.\n\n";
    } catch (const io::error::can_not_open_file &e) {
        std::cerr << "Error: Could not open file - " << e.what() << std::endl;
    } catch (const io::error::too_few_columns &e) {
        std::cerr << "Error: Too few columns - " << e.what() << std::endl;
    } catch (const io::error::too_many_columns &e) {
        std::cerr << "Error: Too many columns - " << e.what() << std::endl;
    } catch (const io::error::escaped_string_not_closed &e) {
        std::cerr << "Error: Unclosed escaped string - " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "Error: Unexpected exception - " << e.what() << std::endl;
    }
}

// 示例3：使用自定义ByteSource
void example_custom_byte_source() {
    std::cout << "=== Example 3: Custom ByteSource ===\n";
    
    try {
        // 从字符串创建ByteSource
        std::string csv_data = "Name,Age,City\nAlice,30,New York\nBob,25,London\nCharlie,35,Paris\n";
        io::NonOwningStringByteSource byte_source(csv_data.data(), csv_data.size());
        
        // 创建LineReader对象
        io::LineReader reader("string_data", std::move(byte_source));
        
        // 读取内容
        char *line;
        int line_num = 0;
        while ((line = reader.next_line()) != nullptr) {
            std::cout << "Line " << ++line_num << ": " << line << std::endl;
        }
        
        std::cout << "Successfully read " << line_num << " lines from string.\n\n";
    } catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << std::endl;
    }
}

// 示例4：网络文件读取（需要启用CSV_IO_HAS_CURL）
#ifdef CSV_IO_HAS_CURL
void example_network_read() {
    std::cout << "=== Example 4: Network File Read ===\n";
    
    try {
        // 创建CurlByteSource对象，设置10秒超时
        io::CurlByteSource byte_source("https://raw.githubusercontent.com/ben-strasser/fast-cpp-csv-parser/master/example.csv", 10);
        
        // 创建LineReader对象
        io::LineReader reader("https://raw.githubusercontent.com/ben-strasser/fast-cpp-csv-parser/master/example.csv", std::move(byte_source));
        
        // 读取内容
        char *line;
        int line_num = 0;
        while ((line = reader.next_line()) != nullptr) {
            std::cout << "Line " << ++line_num << ": " << line << std::endl;
        }
        
        std::cout << "Successfully read " << line_num << " lines from network.\n\n";
    } catch (const io::error::network_timeout &e) {
        std::cerr << "Error: Network timeout - " << e.what() << std::endl;
    } catch (const io::error::io_error &e) {
        std::cerr << "Error: I/O error - " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "Error: Unexpected exception - " << e.what() << std::endl;
    }
}
#endif

// 创建示例CSV文件
void create_example_csv() {
    std::ofstream out("example.csv");
    out << "Name,Age,City\n";
    out << "Alice,30,New York\n";
    out << "Bob,25,London\n";
    out << "Charlie,35,Paris\n";
    out << "David,40,Tokyo\n";
    out.close();
}

int main() {
    std::cout << "fast-cpp-csv-parser Example Usage\n\n";
    
    // 创建示例CSV文件
    create_example_csv();
    
    // 运行示例
    example_basic_file_read();
    example_csv_reader();
    example_custom_byte_source();
    
#ifdef CSV_IO_HAS_CURL
    example_network_read();
#endif
    
    // 清理示例文件
    std::remove("example.csv");
    
    std::cout << "All examples completed!\n";
    return 0;
}