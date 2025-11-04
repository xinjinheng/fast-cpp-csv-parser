cmake_minimum_required(VERSION 3.15)
project(fast-cpp-csv-framework LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Include directories
include_directories(include)
include_directories(include/third_party)

# Find dependencies
find_package(Boost 1.71.0 REQUIRED COMPONENTS filesystem system thread)
find_package(OpenMP REQUIRED)
find_package(MPI OPTIONAL_COMPONENTS CXX)
find_package(TensorFlowLite REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(pugixml REQUIRED)
find_package(yaml-cpp REQUIRED)
find_package(Arrow REQUIRED)
find_package(Parquet REQUIRED)
find_package(Orc REQUIRED)

# Add subdirectories
add_subdirectory(src)
add_subdirectory(tests)
add_subdirectory(tools)
add_subdirectory(examples)

# Create library
add_library(csv_framework STATIC
    src/core/csv_reader.cpp
    src/core/csv_writer.cpp
    src/distributed/distributed_parser_coordinator.cpp
    src/distributed/file_splitter.cpp
    src/distributed/node_communicator.cpp
    src/mapping/mapping_rules.cpp
    src/mapping/type_info.cpp
    src/streaming/stream_parser.cpp
    src/streaming/rule_engine.cpp
    src/streaming/websocket_server.cpp
    src/ml/learning_engine.cpp
    src/fusion/fusion_parser.cpp
)

# Link libraries
target_link_libraries(csv_framework
    Boost::filesystem
    Boost::system
    Boost::thread
    OpenMP::OpenMP_CXX
    TensorFlowLite::TensorFlowLite
    nlohmann_json::nlohmann_json
    pugixml::pugixml
    yaml-cpp
    Arrow::arrow
    Parquet::parquet
    Orc::orc
)

if(MPI_CXX_FOUND)
    target_link_libraries(csv_framework MPI::MPI_CXX)
    target_compile_definitions(csv_framework PRIVATE CSV_USE_MPI)
endif()

if(TensorFlowLite_FOUND)
    target_compile_definitions(csv_framework PRIVATE CSV_USE_TENSORFLOW_LITE)
endif()

if(Arrow_FOUND)
    target_compile_definitions(csv_framework PRIVATE CSV_USE_ARROW)
endif()

if(Parquet_FOUND)
    target_compile_definitions(csv_framework PRIVATE CSV_USE_PARQUET)
endif()

if(Orc_FOUND)
    target_compile_definitions(csv_framework PRIVATE CSV_USE_ORC)
endif()

# Create executable
add_executable(csv_tool src/main.cpp)
target_link_libraries(csv_tool csv_framework)

# Installation
install(TARGETS csv_framework csv_tool
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

install(DIRECTORY include/ DESTINATION include)

# Examples
add_executable(all_modules_example examples/all_modules_example.cpp)
target_link_libraries(all_modules_example csv_framework)

# Testing
enable_testing()
add_test(NAME unit_tests COMMAND unit_tests)
add_test(NAME integration_tests COMMAND integration_tests)
