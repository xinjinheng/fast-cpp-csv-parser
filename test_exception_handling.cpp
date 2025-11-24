#include "csv.h"
#include <iostream>
#include <fstream>
#include <string>
#include <vector>

#ifdef CSV_IO_HAS_CURL
#include <curl/curl.h>
#endif

void test_null_pointer_exceptions() {
    std::cout << "Testing null pointer exceptions..." << std::endl;
    
    try {
        // Test null file name
        io::LineReader reader(nullptr);
    } catch (const io::error::null_pointer &e) {
        std::cout << "✓ Caught expected null pointer exception: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cout << "✗ Caught unexpected exception: " << e.what() << std::endl;
    }
    
    try {
        // Test null byte source
        io::LineReader reader("test.csv", nullptr);
    } catch (const io::error::null_pointer &e) {
        std::cout << "✓ Caught expected null pointer exception: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cout << "✗ Caught unexpected exception: " << e.what() << std::endl;
    }
    
    try {
        // Test null data pointers
        io::LineReader reader("test.csv", nullptr, nullptr);
    } catch (const io::error::null_pointer &e) {
        std::cout << "✓ Caught expected null pointer exception: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cout << "✗ Caught unexpected exception: " << e.what() << std::endl;
    }
    
    std::cout << std::endl;
}

void test_file_not_found() {
    std::cout << "Testing file not found exception..." << std::endl;
    
    try {
        io::LineReader reader("non_existent_file.csv");
    } catch (const io::error::can_not_open_file &e) {
        std::cout << "✓ Caught expected can_not_open_file exception: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cout << "✗ Caught unexpected exception: " << e.what() << std::endl;
    }
    
    std::cout << std::endl;
}

void test_line_length_limit() {
    std::cout << "Testing line length limit exception..." << std::endl;
    
    // Create a file with a very long line
    std::ofstream out("long_line.csv");
    for (int i = 0; i < (1 << 20) + 10; ++i) {
        out << 'a';
    }
    out << std::endl;
    out.close();
    
    try {
        io::LineReader reader("long_line.csv");
        reader.next_line();
    } catch (const io::error::line_length_limit_exceeded &e) {
        std::cout << "✓ Caught expected line_length_limit_exceeded exception: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cout << "✗ Caught unexpected exception: " << e.what() << std::endl;
    }
    
    // Clean up
    std::remove("long_line.csv");
    
    std::cout << std::endl;
}

void test_csv_parser_exceptions() {
    std::cout << "Testing CSV parser exceptions..." << std::endl;
    
    // Create a test CSV file
    std::ofstream out("test.csv");
    out << "col1,col2,col3\n";
    out << "1,2,3\n";
    out << "4,5\n"; // Too few columns
    out << "6,7,8,9\n"; // Too many columns
    out << "10,\"unclosed quote,12\n"; // Unclosed quote
    out.close();
    
    try {
        io::CSVReader<3> reader("test.csv");
        reader.read_header(io::ignore_no_column, "col1", "col2", "col3");
        
        int col1, col2, col3;
        while (reader.read_row(col1, col2, col3)) {
            std::cout << "Read row: " << col1 << ", " << col2 << ", " << col3 << std::endl;
        }
    } catch (const io::error::too_few_columns &e) {
        std::cout << "✓ Caught expected too_few_columns exception: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cout << "✗ Caught unexpected exception: " << e.what() << std::endl;
    }
    
    // Test unclosed quote
    try {
        io::CSVReader<3> reader("test.csv");
        reader.set_header("col1", "col2", "col3");
        
        int col1, col2, col3;
        // Skip first two rows
        reader.next_line();
        reader.next_line();
        reader.next_line();
        reader.read_row(col1, col2, col3);
    } catch (const io::error::escaped_string_not_closed &e) {
        std::cout << "✓ Caught expected escaped_string_not_closed exception: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cout << "✗ Caught unexpected exception: " << e.what() << std::endl;
    }
    
    // Clean up
    std::remove("test.csv");
    
    std::cout << std::endl;
}

#ifdef CSV_IO_HAS_CURL
void test_network_timeout() {
    std::cout << "Testing network timeout exception..." << std::endl;
    
    try {
        // Use a non-routable IP address to trigger timeout
        io::CurlByteSource byte_source("http://10.255.255.1", 1); // 1 second timeout
        char buffer[1024];
        byte_source.read(buffer, sizeof(buffer));
    } catch (const io::error::network_timeout &e) {
        std::cout << "✓ Caught expected network_timeout exception: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cout << "✗ Caught unexpected exception: " << e.what() << std::endl;
    }
    
    std::cout << std::endl;
}
#endif

int main() {
    std::cout << "Running exception handling tests for fast-cpp-csv-parser...\n\n";
    
    test_null_pointer_exceptions();
    test_file_not_found();
    test_line_length_limit();
    test_csv_parser_exceptions();
    
#ifdef CSV_IO_HAS_CURL
    test_network_timeout();
#endif
    
    std::cout << "All tests completed!\n";
    return 0;
}