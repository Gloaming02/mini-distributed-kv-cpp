cmake_minimum_required(VERSION 3.16)
project(mini_distributed_kv_cpp VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(kvcore
    src/common/codec.cpp
    src/storage/storage_engine.cpp
    src/storage/wal.cpp
    src/storage/sstable.cpp
    src/net/socket.cpp
    src/server/kv_server.cpp
)

target_include_directories(kvcore PUBLIC include)

if(WIN32)
    target_link_libraries(kvcore PUBLIC ws2_32)
endif()

add_executable(kv_node src/apps/kv_node.cpp)
target_link_libraries(kv_node PRIVATE kvcore)

add_executable(kv_client src/apps/kv_client.cpp)
target_link_libraries(kv_client PRIVATE kvcore)

add_executable(kv_bench src/apps/kv_bench.cpp)
target_link_libraries(kv_bench PRIVATE kvcore)

add_executable(storage_engine_test tests/storage_engine_test.cpp)
target_link_libraries(storage_engine_test PRIVATE kvcore)

enable_testing()
add_test(NAME storage_engine_test COMMAND storage_engine_test)
