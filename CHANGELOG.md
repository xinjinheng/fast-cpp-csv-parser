# fast-cpp-csv-parser 变更日志

## [增强版] - 2023-10-05

### 新增功能

#### 异常处理体系完善
- 在 `io::error` 命名空间下新增以下异常类型：
  - `null_pointer`: 空指针异常，包含函数名和行号信息
  - `out_of_memory`: 内存分配失败异常，包含函数名和行号信息
  - `network_timeout`: 网络超时异常，包含文件名/URL、函数名和行号信息
  - 增强的 `io_error`: I/O 错误异常，包含文件名/URL、错误码、函数名和行号信息

- 新增异常上下文信息结构体：
  - `with_function_name`: 存储发生异常的函数名
  - `with_line_number`: 存储发生异常的代码行号
  - `with_file_name`: 存储相关的文件名或URL
  - `with_errno`: 存储错误码

#### 网络支持
- 新增 `CurlByteSource` 类（受 `CSV_IO_HAS_CURL` 宏保护），支持通过 HTTP/HTTPS 协议读取远程 CSV 文件
- 实现网络超时检测机制，默认超时时间为 30 秒
- 网络超时发生时抛出 `network_timeout` 异常

#### 配置与监控
- 添加了对超时时间、重试次数等参数的支持（通过 `CurlByteSource` 构造函数）

### 增强功能

#### 空指针防护
- 对所有涉及指针操作的代码添加了空指针检查
- 在 `LineReader` 和 `CSVReader` 的构造函数及初始化方法中，对传入的文件路径、输入流等参数进行有效性校验
- 对字符串操作相关的指针进行边界检查，避免越界访问

#### 内存管理增强
- 为所有动态内存分配操作添加了返回值检查，确保内存分配失败时能抛出明确的 `out_of_memory` 异常
- 在 `CurlByteSource` 中实现了更健壮的内存管理，避免内存泄漏

#### I/O 异常处理增强
- 扩展 `ByteSourceBase` 类体系，增加网络文件读取支持
- 为网络 I/O 操作设置可配置的超时时间
- 增强文件 I/O 异常处理，对 `fopen`、`fread` 等操作的返回值进行全面检查
- 针对不同错误类型（如 EIO、ENOSPC 等）抛出对应的异常

#### 边界条件处理
- 对 `LineReader` 中的缓冲区操作进行强化，确保在处理大文件或特殊格式文件时不会发生缓冲区溢出
- 处理文件描述符和流的异常关闭情况，确保在发生异常时能正确释放资源
- 对 CSV 文件解析过程中的各种边界情况（如超长假值、极端大的列数等）进行处理

#### 线程安全改进
- 完善线程相关资源的管理（如 `AsynchronousReader` 中的线程、互斥锁、条件变量等）
- 确保线程能正确启动和终止，避免资源泄露

### 修改的文件

- `csv.h`: 主要修改文件，包含所有新增的异常类型、`CurlByteSource` 类和增强的异常处理逻辑
  - 新增 `null_pointer`、`out_of_memory`、`network_timeout` 等异常类
  - 新增 `with_function_name`、`with_line_number` 等异常上下文结构体
  - 新增 `CurlByteSource` 类，支持网络文件读取
  - 增强了 `OwningStdIOByteSource`、`NonOwningIStreamByteSource`、`NonOwningStringByteSource` 等类的异常处理
  - 增强了 `LineReader` 和 `CSVReader` 类的异常处理
  - 增强了 `detail` 命名空间中函数的异常处理

### 新增文件

- `test_exception_handling.cpp`: 基本异常处理测试文件
- `comprehensive_test.cpp`: 综合异常处理测试文件
- `example_usage.cpp`: 使用示例文件
- `CMakeLists.txt`: CMake 配置文件
- `Makefile`: Makefile 配置文件
- `README_EXCEPTION_HANDLING.md`: 异常处理增强说明文档
- `CHANGELOG.md`: 变更日志文件

### 编译选项

- `CSV_IO_HAS_CURL`: 定义此宏以启用网络文件读取功能，需要链接 curl 库
- `CSV_IO_NO_THREAD`: 定义此宏以禁用异步读取功能

### 使用示例

```cpp
// 基本异常处理
try {
    io::LineReader reader("non_existent_file.csv");
} catch (const io::error::can_not_open_file &e) {
    std::cerr << "Error opening file: " << e.what() << std::endl;
}

// 网络文件读取（需要启用 CSV_IO_HAS_CURL）
try {
    io::CurlByteSource byte_source("https://example.com/data.csv", 10); // 10秒超时
    io::LineReader reader("https://example.com/data.csv", std::move(byte_source));
    // 读取并处理数据
} catch (const io::error::network_timeout &e) {
    std::cerr << "Network timeout: " << e.what() << std::endl;
}
```

### 测试

库中包含两个测试文件：
- `test_exception_handling.cpp`: 测试基本的异常处理功能
- `comprehensive_test.cpp`: 综合测试所有异常处理功能

可以使用 CMake 或 Makefile 编译和运行测试：

```bash
# 使用 CMake
mkdir build && cd build
cmake -DCSV_IO_HAS_CURL=ON ..
make
./test_exception_handling
./comprehensive_test

# 使用 Makefile
make CSV_IO_HAS_CURL=1
make run_tests
make run_comprehensive_tests
```

### 注意事项

1. 所有新增异常都继承自 `std::exception`，因此可以使用 `catch (const std::exception &e)` 捕获所有异常
2. 异常信息包含详细的上下文，有助于快速定位问题
3. 网络功能需要额外的 curl 库支持
4. 建议在使用库的所有公共接口时都添加适当的异常处理
5. 增强后的库保持了与原库的向后兼容性