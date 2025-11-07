#include <iostream>
#include <fstream>
#include <string>
#include "csv.h"

int main() {
    // 测试1: 文件路径为空指针
    try {
        io::LineReader reader(nullptr);
        std::cout << "测试1失败: 文件路径为空指针时未抛出异常" << std::endl;
    } catch (const io::error::file_path_empty& e) {
        std::cout << "测试1通过: 文件路径为空指针时抛出异常: " << e.what() << std::endl;
    } catch (...) {
        std::cout << "测试1失败: 文件路径为空指针时抛出了未知异常" << std::endl;
    }

    // 测试2: 创建一个简单的CSV文件用于测试
    std::ofstream test_file("test.csv");
    test_file << "Name,Age,City\n";
    test_file << "Alice,25,New York\n";
    test_file << "Bob,30,London\n";
    test_file << "Charlie,35,Paris\n";
    test_file.close();

    // 测试3: 正常读取CSV文件
    try {
        io::CSVReader<3> reader("test.csv");
        reader.read_header(io::ignore_extra_column, "Name", "Age", "City");
        std::string name;
        int age;
        std::string city;
        while (reader.read_row(name, age, city)) {
            std::cout << "测试3: 读取行 - Name: " << name << ", Age: " << age << ", City: " << city << std::endl;
        }
        std::cout << "测试3通过: 正常读取CSV文件" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "测试3失败: 读取CSV文件时抛出异常: " << e.what() << std::endl;
    }

    // 测试4: 列数不匹配
    try {
        io::CSVReader<4> reader("test.csv"); // 预期4列，但实际只有3列
        reader.read_header(io::ignore_extra_column, "Name", "Age", "City", "Country");
        std::string name, city, country;
        int age;
        while (reader.read_row(name, age, city, country)) {
            // 不会执行到这里
        }
        std::cout << "测试4失败: 列数不匹配时未抛出异常" << std::endl;
    } catch (const io::error::column_count_mismatch& e) {
        std::cout << "测试4通过: 列数不匹配时抛出异常: " << e.what() << std::endl;
    } catch (...) {
        std::cout << "测试4失败: 列数不匹配时抛出了未知异常" << std::endl;
    }

    // 测试5: 测试字符串源
    try {
        const char* csv_data = "Name,Age\nAlice,25\nBob,30\n";
        io::LineReader reader("test_string.csv", csv_data, csv_data + strlen(csv_data));
        char* line;
        int line_count = 0;
        while ((line = reader.next_line()) != nullptr) {
            std::cout << "测试5: 读取字符串行 " << line_count++ << ": " << line << std::endl;
        }
        std::cout << "测试5通过: 正常读取字符串源" << std::endl;
    } catch (const std::exception& e) {
        std::cout << "测试5失败: 读取字符串源时抛出异常: " << e.what() << std::endl;
    }

    // 清理测试文件
    std::remove("test.csv");

    return 0;
}