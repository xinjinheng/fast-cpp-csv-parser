cmake_minimum_required(VERSION 3.10)
project(fast-cpp-csv-parser)

# 设置C++标准
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED True)

# 选项：是否启用CURL支持
option(CSV_IO_HAS_CURL "Enable CURL support for network file reading" OFF)

# 选项：是否启用测试
option(BUILD_TESTS "Build test executable" ON)

# 选项：是否启用示例
option(BUILD_EXAMPLES "Build example executable" ON)

# 库文件
add_library(csv INTERFACE)
target_include_directories(csv INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

# 如果启用CURL支持
if(CSV_IO_HAS_CURL)
    find_package(CURL REQUIRED)
    target_compile_definitions(csv INTERFACE CSV_IO_HAS_CURL)
    target_link_libraries(csv INTERFACE ${CURL_LIBRARIES})
    target_include_directories(csv INTERFACE ${CURL_INCLUDE_DIRS})
endif()

# 编译测试程序
if(BUILD_TESTS)
    add_executable(test_exception_handling test_exception_handling.cpp)
    target_link_libraries(test_exception_handling PRIVATE csv)
    
    add_executable(comprehensive_test comprehensive_test.cpp)
    target_link_libraries(comprehensive_test PRIVATE csv)
endif()

# 编译示例程序
if(BUILD_EXAMPLES)
    add_executable(example_usage example_usage.cpp)
    target_link_libraries(example_usage PRIVATE csv)
endif()

# 安装库
install(FILES csv.h DESTINATION include)

# 打印配置信息
message(STATUS "fast-cpp-csv-parser configuration:")
message(STATUS "  CSV_IO_HAS_CURL: ${CSV_IO_HAS_CURL}")
message(STATUS "  BUILD_TESTS: ${BUILD_TESTS}")
message(STATUS "  BUILD_EXAMPLES: ${BUILD_EXAMPLES}")
if(CSV_IO_HAS_CURL)
    message(STATUS "  CURL_VERSION: ${CURL_VERSION_STRING}")
endif()