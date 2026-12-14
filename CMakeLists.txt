cmake_minimum_required(VERSION 3.20)

project(FileSync VERSION 0.1.0 LANGUAGES CXX)

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(filesync
    src/main.cpp
    src/scanner.cpp
    src/sync.cpp
    src/hasher.cpp
    src/state.cpp
    src/roots.cpp
    src/network_ops.cpp
    src/connection.cpp
    src/protocol.cpp
    src/file_transfer.cpp
)

add_executable(network_server
    src/network_server.cpp
    src/connection.cpp
    src/protocol.cpp
    src/file_transfer.cpp
    src/roots.cpp
    src/scanner.cpp
    src/hasher.cpp
    src/server_handler.cpp
)

# For Testing:
# add_executable(network_client
#     src/network_client.cpp
#     src/connection.cpp
#     src/protocol.cpp
#     src/file_transfer.cpp
#     src/roots.cpp
#     src/scanner.cpp
#     src/network_ops.cpp
# )

target_link_libraries(filesync PRIVATE OpenSSL::Crypto)
target_link_libraries(network_server PRIVATE OpenSSL::Crypto)


include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.zip
    )
    
    FetchContent_MakeAvailable(googletest)
    
    enable_testing()
    
    add_executable(filesync_tests
    test/sync_test.cpp
    test/connection_test.cpp
    test/roots_test.cpp
    test/network_commands_test.cpp
    src/sync.cpp
    src/hasher.cpp
    src/state.cpp
    src/scanner.cpp
    src/roots.cpp
    src/connection.cpp
    src/protocol.cpp
    src/file_transfer.cpp
    src/server_handler.cpp
    src/network_ops.cpp
    test/remote_sync_test.cpp
)

target_include_directories(filesync_tests PRIVATE src)

target_link_libraries(filesync_tests
    PRIVATE
    GTest::gtest_main
    OpenSSL::Crypto
    Threads::Threads
)

include(GoogleTest)

gtest_discover_tests(filesync_tests)