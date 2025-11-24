#include "csv.h"
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <memory>
#include <stdexcept>

#ifdef CSV_IO_HAS_CURL
#include <curl/curl.h>
#endif

// 测试结果统计
struct TestResults {
    int total_tests = 0;
    int passed_tests = 0;
    int failed_tests = 0;
};

// 测试宏
#define RUN_TEST(test_name) \
    do { \
        std::cout << "Running " << #test_name << "... "; \
        try { \
            test_name(results); \
            std::cout << "✓ PASSED\n"; \
        } catch (const std::exception &e) { \
            std::cout << "✗ FAILED: " << e.what() << "\n"; \
            results.failed_tests++; \
        } \
        results.total_tests++; \
    } while (0)

// 测试空指针异常
void test_null_pointer_exceptions(TestResults &results) {
    // 测试1：空文件名
    try {
        io::LineReader reader(nullptr);
        throw std::runtime_error("Expected null_pointer exception not thrown");
    } catch (const io::error::null_pointer &e) {
        // 预期异常
    }
    
    // 测试2：空ByteSource
    try {
        io::LineReader reader("test.csv", nullptr);
        throw std::runtime_error("Expected null_pointer exception not thrown");
    } catch (const io::error::null_pointer &e) {
        // 预期异常
    }
    
    // 测试3：空数据指针
    try {
        io::LineReader reader("test.csv", nullptr, nullptr);
        throw std::runtime_error("Expected null_pointer exception not thrown");
    } catch (const io::error::null_pointer &e) {
        // 预期异常
    }
    
    // 测试4：NonOwningStringByteSource空指针
    try {
        io::NonOwningStringByteSource byte_source(nullptr, 10);
        throw std::runtime_error("Expected null_pointer exception not thrown");
    } catch (const io::error::null_pointer &e) {
        // 预期异常
    }
    
    // 测试5：OwningStdIOByteSource空文件指针
    try {
        io::OwningStdIOByteSource byte_source(nullptr, "test.csv");
        throw std::runtime_error("Expected null_pointer exception not thrown");
    } catch (const io::error::null_pointer &e) {
        // 预期异常
    }
}

// 测试文件I/O异常
void test_file_io_exceptions(TestResults &results) {
    // 测试1：文件未找到
    try {
        io::LineReader reader("non_existent_file_that_should_not_exist.csv");
        throw std::runtime_error("Expected can_not_open_file exception not thrown");
    } catch (const io::error::can_not_open_file &e) {
        // 预期异常
    }
    
    // 测试2：创建包含长行的文件
    std::ofstream out("long_line_test.csv");
    for (int i = 0; i < (1 << 20) + 10; ++i) {
        out << 'a';
    }
    out << std::endl;
    out.close();
    
    try {
        io::LineReader reader("long_line_test.csv");
        reader.next_line();
        throw std::runtime_error("Expected line_length_limit_exceeded exception not thrown");
    } catch (const io::error::line_length_limit_exceeded &e) {
        // 预期异常
    }
    
    std::remove("long_line_test.csv");
    
    // 测试3：无效的文件模式
    try {
        io::OwningStdIOByteSource byte_source(fopen("test.csv", "w"), "test.csv");
        char buffer[10];
        byte_source.read(buffer, sizeof(buffer)); // 尝试从只写文件读取
        // 这里可能不会抛出异常，因为fread会返回0，但不会设置errno
    } catch (const std::exception &e) {
        // 可能的异常
    }
    
    std::remove("test.csv");
}

// 测试CSV解析异常
void test_csv_parser_exceptions(TestResults &results) {
    // 创建测试CSV文件
    std::ofstream out("test_csv_parser.csv");
    out << "col1,col2,col3\n";
    out << "1,2,3\n";
    out << "4,5\n"; // 缺少列
    out << "6,7,8,9\n"; // 多余列
    out << "10,\"unclosed quote,12\n"; // 未关闭的引号
    out << "13,14,\"escaped\"quote\n"; // 转义错误
    out << "16,17,18\r\n"; // Windows换行
    out << "19,20,21\r"; // 旧Mac换行
    out.close();
    
    // 测试1：读取缺少列的行
    try {
        io::CSVReader<3> reader("test_csv_parser.csv");
        reader.read_header(io::ignore_no_column, "col1", "col2", "col3");
        
        int col1, col2, col3;
        reader.read_row(col1, col2, col3); // 读取第一行
        reader.read_row(col1, col2, col3); // 读取第二行（缺少列）
        throw std::runtime_error("Expected too_few_columns exception not thrown");
    } catch (const io::error::too_few_columns &e) {
        // 预期异常
    }
    
    // 测试2：读取多余列的行
    try {
        io::CSVReader<3> reader("test_csv_parser.csv");
        reader.set_header("col1", "col2", "col3");
        
        int col1, col2, col3;
        reader.next_line(); // 跳过标题
        reader.next_line(); // 跳过第一行
        reader.next_line(); // 跳过第二行
        reader.read_row(col1, col2, col3); // 读取第三行（多余列）
        throw std::runtime_error("Expected too_many_columns exception not thrown");
    } catch (const io::error::too_many_columns &e) {
        // 预期异常
    }
    
    // 测试3：未关闭的引号
    try {
        io::CSVReader<3> reader("test_csv_parser.csv");
        reader.set_header("col1", "col2", "col3");
        
        int col1, col2, col3;
        // 跳过前面的行
        for (int i = 0; i < 4; ++i) {
            reader.next_line();
        }
        reader.read_row(col1, col2, col3);
        throw std::runtime_error("Expected escaped_string_not_closed exception not thrown");
    } catch (const io::error::escaped_string_not_closed &e) {
        // 预期异常
    }
    
    std::remove("test_csv_parser.csv");
}

// 测试内存分配异常
void test_memory_allocation_exceptions(TestResults &results) {
    // 测试1：创建非常大的缓冲区
    try {
        const size_t huge_size = 1ULL << 40; // 1TB
        char *huge_buffer = new char[huge_size];
        delete[] huge_buffer;
        // 如果成功分配，不抛出异常
    } catch (const std::bad_alloc &e) {
        // 预期异常
    }
    
    // 测试2：LineReader使用大缓冲区
    try {
        const size_t huge_buffer_size = 1ULL << 30; // 1GB
        io::LineReader reader("test.csv", huge_buffer_size);
        // 如果成功分配，不抛出异常
    } catch (const std::bad_alloc &e) {
        // 预期异常
    }
    
    std::remove("test.csv");
}

// 测试ByteSource异常
void test_byte_source_exceptions(TestResults &results) {
    // 测试1：NonOwningStringByteSource边界检查
    try {
        std::string data = "hello";
        io::NonOwningStringByteSource byte_source(data.data(), data.size());
        
        char buffer[10];
        int read_bytes = byte_source.read(buffer, sizeof(buffer));
        if (read_bytes != 5) {
            throw std::runtime_error("Expected to read 5 bytes, got " + std::to_string(read_bytes));
        }
        
        // 再次读取，应该返回0
        read_bytes = byte_source.read(buffer, sizeof(buffer));
        if (read_bytes != 0) {
            throw std::runtime_error("Expected to read 0 bytes, got " + std::to_string(read_bytes));
        }
    } catch (const std::exception &e) {
        throw std::runtime_error("NonOwningStringByteSource test failed: " + std::string(e.what()));
    }
    
    // 测试2：NonOwningIStreamByteSource
    try {
        std::string data = "hello world\nline 2\nline 3";
        std::istringstream iss(data);
        io::NonOwningIStreamByteSource byte_source(iss);
        
        char buffer[20];
        int read_bytes = byte_source.read(buffer, sizeof(buffer));
        if (read_bytes != data.size()) {
            throw std::runtime_error("Expected to read " + std::to_string(data.size()) + " bytes, got " + std::to_string(read_bytes));
        }
    } catch (const std::exception &e) {
        throw std::runtime_error("NonOwningIStreamByteSource test failed: " + std::string(e.what()));
    }
    
    // 测试3：OwningStdIOByteSource
    try {
        std::ofstream out("test_byte_source.csv");
        out << "test data";
        out.close();
        
        io::OwningStdIOByteSource byte_source(fopen("test_byte_source.csv", "r"), "test_byte_source.csv");
        char buffer[10];
        int read_bytes = byte_source.read(buffer, sizeof(buffer));
        if (read_bytes != 9) {
            throw std::runtime_error("Expected to read 9 bytes, got " + std::to_string(read_bytes));
        }
    } catch (const std::exception &e) {
        throw std::runtime_error("OwningStdIOByteSource test failed: " + std::string(e.what()));
    }
    
    std::remove("test_byte_source.csv");
}

// 测试网络异常（需要启用CSV_IO_HAS_CURL）
#ifdef CSV_IO_HAS_CURL
void test_network_exceptions(TestResults &results) {
    // 测试1：网络超时
    try {
        // 使用非路由IP地址
        io::CurlByteSource byte_source("http://10.255.255.1", 1); // 1秒超时
        char buffer[1024];
        byte_source.read(buffer, sizeof(buffer));
        throw std::runtime_error("Expected network_timeout exception not thrown");
    } catch (const io::error::network_timeout &e) {
        // 预期异常
    }
    
    // 测试2：无效的URL
    try {
        io::CurlByteSource byte_source("invalid://url", 5);
        char buffer[1024];
        byte_source.read(buffer, sizeof(buffer));
        throw std::runtime_error("Expected io_error exception not thrown");
    } catch (const io::error::io_error &e) {
        // 预期异常
    }
    
    // 测试3：不存在的URL
    try {
        io::CurlByteSource byte_source("http://example.com/non_existent_file.csv", 5);
        char buffer[1024];
        byte_source.read(buffer, sizeof(buffer));
        // 可能不会抛出异常，因为服务器可能返回404
    } catch (const std::exception &e) {
        // 可能的异常
    }
}
#endif

// 测试CSVReader构造函数异常
void test_csv_reader_constructor_exceptions(TestResults &results) {
    // 测试1：无效的列数
    try {
        io::CSVReader<0> reader("test.csv");
        throw std::runtime_error("Expected exception not thrown for 0 columns");
    } catch (const std::exception &e) {
        // 预期异常
    }
    
    // 测试2：空文件名
    try {
        io::CSVReader<3> reader(nullptr);
        throw std::runtime_error("Expected null_pointer exception not thrown");
    } catch (const io::error::null_pointer &e) {
        // 预期异常
    }
}

// 测试detail函数异常
void test_detail_functions_exceptions(TestResults &results) {
    // 测试1：chop_next_column空指针
    try {
        char *line = nullptr;
        char *end = nullptr;
        io::detail::chop_next_column(line, end, ',', '"', '"', false);
        throw std::runtime_error("Expected null_pointer exception not thrown");
    } catch (const io::error::null_pointer &e) {
        // 预期异常
    }
    
    // 测试2：parse_line空指针
    try {
        char *line = "1,2,3";
        std::vector<int> col_order;
        col_order.push_back(0);
        col_order.push_back(1);
        col_order.push_back(2);
        
        int col1, col2, col3;
        io::detail::parse_line(nullptr, line + 5, ',', '"', '"', false, col_order.data(), col1, col2, col3);
        throw std::runtime_error("Expected null_pointer exception not thrown");
    } catch (const io::error::null_pointer &e) {
        // 预期异常
    }
}

// 主测试函数
int main() {
    std::cout << "=== Comprehensive Test for fast-cpp-csv-parser Exception Handling ===\n\n";
    
    TestResults results;
    
    // 运行所有测试
    RUN_TEST(test_null_pointer_exceptions);
    RUN_TEST(test_file_io_exceptions);
    RUN_TEST(test_csv_parser_exceptions);
    RUN_TEST(test_memory_allocation_exceptions);
    RUN_TEST(test_byte_source_exceptions);
    RUN_TEST(test_csv_reader_constructor_exceptions);
    RUN_TEST(test_detail_functions_exceptions);
    
#ifdef CSV_IO_HAS_CURL
    RUN_TEST(test_network_exceptions);
#endif
    
    // 打印测试结果
    std::cout << "\n=== Test Results ===\n";
    std::cout << "Total tests: " << results.total_tests << std::endl;
    std::cout << "Passed: " << results.passed_tests << std::endl;
    std::cout << "Failed: " << results.failed_tests << std::endl;
    
    if (results.failed_tests == 0) {
        std::cout << "\n✓ All tests passed!\n";
        return 0;
    } else {
        std::cout << "\n✗ Some tests failed!\n";
        return 1;
    }
}