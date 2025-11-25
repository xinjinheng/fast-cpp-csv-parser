#include "csv.h"
#include <iostream>
#include <string>

int main() {
    try {
        // 测试1：正常读取CSV文件
        std::cout << "Test 1: Reading normal CSV file..." << std::endl;
        io::CSVReader<3> in("test.csv");
        in.read_header(io::ignore_extra_column, "col1", "col2", "col3");
        std::string col1, col2, col3;
        while (in.read_row(col1, col2, col3)) {
            std::cout << "Row: " << col1 << ", " << col2 << ", " << col3 << std::endl;
        }
        std::cout << "Test 1 passed!" << std::endl;

        // 测试2：读取不存在的文件
        std::cout << "\nTest 2: Reading non-existent file..." << std::endl;
        try {
            io::CSVReader<3> in2("non_existent.csv");
            std::cout << "Test 2 failed!" << std::endl;
        } catch (const io::error::can_not_open_file &e) {
            std::cout << "Caught expected exception: " << e.what() << std::endl;
            std::cout << "Test 2 passed!" << std::endl;
        }

        // 测试3：读取空指针
        std::cout << "\nTest 3: Reading null pointer..." << std::endl;
        try {
            io::LineReader lr(nullptr);
            std::cout << "Test 3 failed!" << std::endl;
        } catch (const io::error::null_pointer &e) {
            std::cout << "Caught expected exception: " << e.what() << std::endl;
            std::cout << "Test 3 passed!" << std::endl;
        }

        // 测试4：读取格式错误的CSV文件
        std::cout << "\nTest 4: Reading malformed CSV file..." << std::endl;
        try {
            io::CSVReader<3> in4("malformed.csv");
            in4.read_header(io::ignore_extra_column, "col1", "col2", "col3");
            std::string c1, c2, c3;
            while (in4.read_row(c1, c2, c3)) {
                std::cout << "Row: " << c1 << ", " << c2 << ", " << c3 << std::endl;
            }
            std::cout << "Test 4 passed!" << std::endl;
        } catch (const std::exception &e) {
            std::cout << "Caught exception: " << e.what() << std::endl;
            std::cout << "Test 4 failed!" << std::endl;
        }

        std::cout << "\nAll tests completed!" << std::endl;

    } catch (const std::exception &e) {
        std::cout << "Unexpected exception: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
