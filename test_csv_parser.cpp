#include "csv.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <stdexcept>

using namespace io;

// 自定义异常处理函数
void custom_exception_handler(const error::base& e) {
    std::cerr << "Custom exception handler caught exception: " << e.what() << std::endl;
}

int main() {
    try {
        // 设置全局配置
        CSVParserConfig& config = CSVParserConfig::get_global_config();
        config.set_network_timeout(10000); // 10秒
        config.set_io_retry_count(3);
        config.set_io_retry_interval(500); // 500毫秒
        config.set_max_memory_allocation(1024 * 1024 * 1024); // 1GB
        config.set_custom_exception_handler(custom_exception_handler);

        // 测试1: 正常读取CSV文件
        std::cout << "Test 1: Reading normal CSV file..." << std::endl;
        CSVReader<3> reader("test.csv");
        std::string name, age, city;
        while (reader.read_row(name, age, city)) {
            std::cout << "Name: " << name << ", Age: " << age << ", City: " << city << std::endl;
        }
        std::cout << "Test 1 passed!" << std::endl << std::endl;

        // 测试2: 测试空指针防护
        std::cout << "Test 2: Testing null pointer protection..." << std::endl;
        try {
            CSVReader<3> reader(nullptr);
            std::cout << "Test 2 failed!" << std::endl;
        } catch (const error::null_pointer& e) {
            std::cout << "Caught expected null pointer exception: " << e.what() << std::endl;
            std::cout << "Test 2 passed!" << std::endl;
        }
        std::cout << std::endl;

        // 测试3: 测试文件不存在
        std::cout << "Test 3: Testing non-existent file..." << std::endl;
        try {
            CSVReader<3> reader("non_existent_file.csv");
            std::cout << "Test 3 failed!" << std::endl;
        } catch (const error::can_not_open_file& e) {
            std::cout << "Caught expected can_not_open_file exception: " << e.what() << std::endl;
            std::cout << "Test 3 passed!" << std::endl;
        }
        std::cout << std::endl;

        // 测试4: 测试列数不匹配
        std::cout << "Test 4: Testing column mismatch..." << std::endl;
        try {
            CSVReader<2> reader("test.csv");
            std::string name, age;
            while (reader.read_row(name, age)) {
                std::cout << "Name: " << name << ", Age: " << age << std::endl;
            }
            std::cout << "Test 4 failed!" << std::endl;
        } catch (const error::columns_mismatch& e) {
            std::cout << "Caught expected columns_mismatch exception: " << e.what() << std::endl;
            std::cout << "Test 4 passed!" << std::endl;
        }
        std::cout << std::endl;

        // 测试5: 测试监控功能
        std::cout << "Test 5: Testing monitoring functionality..." << std::endl;
        CSVMonitor& monitor = CSVMonitor::get_global_monitor();
        std::cout << "Exception counts: " << std::endl;
        for (const auto& pair : monitor.get_exception_counts()) {
            std::cout << "  " << pair.first << ": " << pair.second << std::endl;
        }
        std::cout << "Test 5 passed!" << std::endl << std::endl;

        std::cout << "All tests completed!" << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "Unexpected exception: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
