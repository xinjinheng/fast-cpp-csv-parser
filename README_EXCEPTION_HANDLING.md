# fast-cpp-csv-parser 异常处理增强

本文档介绍了对 fast-cpp-csv-parser 库进行的异常处理机制增强，旨在提升库的健壮性和稳定性。

## 新增异常类型

在 `io::error` 命名空间下新增了以下异常类型：

### null_pointer
空指针异常，当尝试解引用空指针时抛出。
包含以下上下文信息：
- 函数名
- 代码行号

### out_of_memory
内存分配失败异常，当 `new` 或 `malloc` 等内存分配操作失败时抛出。
包含以下上下文信息：
- 函数名
- 代码行号

### network_timeout
网络超时异常，当网络 I/O 操作超过指定超时时间时抛出。
包含以下上下文信息：
- 文件名/URL
- 函数名
- 代码行号

### io_error
I/O 错误异常，当文件或网络 I/O 操作失败时抛出。
包含以下上下文信息：
- 文件名/URL
- 错误码（errno）
- 函数名
- 代码行号

## 增强的异常处理功能

### 空指针防护
- 对所有涉及指针操作的代码添加了空指针检查
- 在构造函数和初始化方法中对传入的参数进行有效性校验
- 避免因空指针导致的崩溃

### 内存分配失败处理
- 为所有动态内存分配操作添加了返回值检查
- 内存分配失败时抛出明确的 `out_of_memory` 异常

### 边界检查
- 对字符串操作相关的指针进行边界检查
- 避免越界访问导致的未定义行为

### 网络支持（可选）
- 新增 `CurlByteSource` 类，支持通过 HTTP/HTTPS 协议读取远程 CSV 文件
- 实现了网络超时检测机制，默认超时时间为 30 秒
- 网络超时发生时抛出 `network_timeout` 异常

### I/O 异常处理增强
- 对 `fopen`、`fread` 等操作的返回值进行全面检查
- 针对不同错误类型抛出对应的异常
- 提供更详细的错误上下文信息

## 使用示例

### 基本异常处理

```cpp
#include "csv.h"
#include <iostream>

int main() {
    try {
        // 尝试打开不存在的文件
        io::LineReader reader("non_existent_file.csv");
    } catch (const io::error::can_not_open_file &e) {
        std::cerr << "Error opening file: " << e.what() << std::endl;
    } catch (const io::error::null_pointer &e) {
        std::cerr << "Null pointer error: " << e.what() << std::endl;
    } catch (const io::error::out_of_memory &e) {
        std::cerr << "Memory allocation error: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "Unexpected error: " << e.what() << std::endl;
    }
    
    return 0;
}
```

### 网络文件读取

```cpp
#ifdef CSV_IO_HAS_CURL
#include "csv.h"
#include <iostream>

int main() {
    try {
        // 从远程 URL 读取 CSV 文件，设置 10 秒超时
        io::CurlByteSource byte_source("https://example.com/data.csv", 10);
        io::LineReader reader("https://example.com/data.csv", std::move(byte_source));
        
        // 读取并处理 CSV 数据
        char *line;
        while ((line = reader.next_line()) != nullptr) {
            std::cout << line << std::endl;
        }
    } catch (const io::error::network_timeout &e) {
        std::cerr << "Network timeout: " << e.what() << std::endl;
    } catch (const io::error::io_error &e) {
        std::cerr << "I/O error: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "Unexpected error: " << e.what() << std::endl;
    }
    
    return 0;
}
#endif
```

### CSV 解析异常处理

```cpp
#include "csv.h"
#include <iostream>

int main() {
    try {
        io::CSVReader<3> reader("test.csv");
        reader.read_header(io::ignore_no_column, "col1", "col2", "col3");
        
        int col1, col2, col3;
        while (reader.read_row(col1, col2, col3)) {
            // 处理每一行数据
        }
    } catch (const io::error::too_few_columns &e) {
        std::cerr << "Too few columns: " << e.what() << std::endl;
    } catch (const io::error::too_many_columns &e) {
        std::cerr << "Too many columns: " << e.what() << std::endl;
    } catch (const io::error::escaped_string_not_closed &e) {
        std::cerr << "Unclosed escaped string: " << e.what() << std::endl;
    } catch (const io::error::line_length_limit_exceeded &e) {
        std::cerr << "Line too long: " << e.what() << std::endl;
    } catch (const std::exception &e) {
        std::cerr << "Unexpected error: " << e.what() << std::endl;
    }
    
    return 0;
}
```

## 编译选项

### CSV_IO_HAS_CURL
定义此宏以启用网络文件读取功能。需要链接 curl 库。

示例编译命令：
```bash
g++ -o test test.cpp -DCSV_IO_HAS_CURL -lcurl
```

### CSV_IO_NO_THREAD
定义此宏以禁用异步读取功能，仅使用同步读取。

## 注意事项

1. 所有异常都继承自 `std::exception`，因此可以使用 `catch (const std::exception &e)` 捕获所有异常。
2. 异常信息包含详细的上下文，有助于快速定位问题。
3. 网络功能需要额外的 curl 库支持。
4. 建议在使用库的所有公共接口时都添加适当的异常处理。

## 测试

库中包含一个测试文件 `test_exception_handling.cpp`，可以用来验证异常处理功能是否正常工作。

编译并运行测试：
```bash
g++ -o test_exception_handling test_exception_handling.cpp -DCSV_IO_HAS_CURL -lcurl
./test_exception_handling
```

测试将验证以下场景：
- 空指针异常
- 文件未找到异常
- 行长度限制异常
- CSV 解析异常
- 网络超时异常（如果启用了网络支持）