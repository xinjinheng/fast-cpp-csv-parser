# Makefile for fast-cpp-csv-parser

# 编译器
CXX = g++

# 编译选项
CXXFLAGS = -std=c++11 -Wall -Wextra -O2

# 链接选项
LDFLAGS = 

# 目标文件
TARGETS = 

# 选项：是否启用CURL支持
CSV_IO_HAS_CURL ?= 0

# 选项：是否编译测试
BUILD_TESTS ?= 1

# 选项：是否编译示例
BUILD_EXAMPLES ?= 1

# 如果启用CURL支持
ifeq ($(CSV_IO_HAS_CURL), 1)
    CXXFLAGS += -DCSV_IO_HAS_CURL
    LDFLAGS += -lcurl
endif

# 测试程序
ifneq ($(BUILD_TESTS), 0)
    TARGETS += test_exception_handling comprehensive_test
endif

# 示例程序
ifneq ($(BUILD_EXAMPLES), 0)
    TARGETS += example_usage
endif

# 默认目标
all: $(TARGETS)

# 测试程序
 test_exception_handling: test_exception_handling.cpp csv.h
	$(CXX) $(CXXFLAGS) -o $@ $< $(LDFLAGS)

# 综合测试程序
comprehensive_test: comprehensive_test.cpp csv.h
	$(CXX) $(CXXFLAGS) -o $@ $< $(LDFLAGS)

# 示例程序
example_usage: example_usage.cpp csv.h
	$(CXX) $(CXXFLAGS) -o $@ $< $(LDFLAGS)

# 清理
clean:
	rm -f $(TARGETS)

# 运行测试
run_tests: test_exception_handling
	./test_exception_handling

# 运行综合测试
run_comprehensive_tests: comprehensive_test
	./comprehensive_test

# 运行示例
run_example: example_usage
	./example_usage

# 安装库
install: csv.h
	install -m 644 csv.h /usr/local/include

# 卸载库
uninstall:
	rm -f /usr/local/include/csv.h

# 帮助
help:
	@echo "fast-cpp-csv-parser Makefile"
	@echo ""
	@echo "Options:"
	@echo "  CSV_IO_HAS_CURL=1  Enable CURL support for network file reading (default: 0)"
	@echo "  BUILD_TESTS=0      Disable building test executable (default: 1)"
	@echo "  BUILD_EXAMPLES=0   Disable building example executable (default: 1)"
	@echo ""
	@echo "Targets:"
	@echo "  all           Build all enabled targets"
	@echo "  test_exception_handling  Build test executable"
	@echo "  example_usage Build example executable"
	@echo "  clean         Clean up build files"
	@echo "  run_tests     Run the basic test executable"
	@echo "  run_comprehensive_tests Run the comprehensive test executable"
	@echo "  run_example   Run the example executable"
	@echo "  install       Install the library header"
	@echo "  uninstall     Uninstall the library header"
	@echo "  help          Show this help message"

.PHONY: all clean run_tests run_example install uninstall help