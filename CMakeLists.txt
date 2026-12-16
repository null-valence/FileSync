cmake_minimum_required(VERSION 3.20)

project(FileSync VERSION 0.1.0 LANGUAGES CXX)

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(filesync_core STATIC
    src/connection.cpp
    src/file_transfer.cpp
    src/hasher.cpp
    src/network_ops.cpp
    src/protocol.cpp
    src/roots.cpp
    src/scanner.cpp
    src/server_handler.cpp
    src/state.cpp
    src/sync.cpp
)

target_include_directories(filesync_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(filesync_core PUBLIC
    OpenSSL::Crypto
    Threads::Threads
)

add_executable(filesync
    src/main.cpp
)

target_link_libraries(filesync PRIVATE filesync_core)

add_executable(network_server
    src/network_server.cpp
)

target_link_libraries(network_server PRIVATE filesync_core)

include(FetchContent)

set(FETCHCONTENT_QUIET OFF)
FetchContent_Declare(googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)

FetchContent_MakeAvailable(googletest)
    
enable_testing()
    
add_executable(filesync_tests
    test/connection_test.cpp
    test/network_commands_test.cpp
    test/remote_sync_test.cpp
    test/roots_test.cpp
    test/sync_test.cpp
)

target_link_libraries(filesync_tests PRIVATE
    GTest::gtest_main
    filesync_core
)

include(GoogleTest)

gtest_discover_tests(filesync_tests)

target_compile_options(filesync_core PRIVATE -Wall -Wextra -Wpedantic)
target_compile_options(filesync PRIVATE -Wall -Wextra -Wpedantic)
target_compile_options(network_server PRIVATE -Wall -Wextra -Wpedantic)
target_compile_options(filesync_tests PRIVATE -Wall -Wextra -Wpedantic)
