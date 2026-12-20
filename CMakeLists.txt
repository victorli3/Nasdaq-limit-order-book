cmake_minimum_required(VERSION 3.20)
project(itch-lob LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    set(CMAKE_CXX_FLAGS_RELEASE "-O3 -march=native -DNDEBUG")
elseif(CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer
                        -fno-sanitize-recover=undefined)
    add_link_options(-fsanitize=address,undefined)
else()
    message(FATAL_ERROR "Choose Release or Debug")
endif()

add_library(itch src/mapped_file.cpp src/book_baseline.cpp src/book_fast.cpp)
target_include_directories(itch PUBLIC src)

add_executable(itch-stats apps/itch_stats.cpp)
target_link_libraries(itch-stats PRIVATE itch)
add_executable(itch-slice apps/itch_slice.cpp)
target_link_libraries(itch-slice PRIVATE itch)
add_executable(itch-replay apps/itch_replay.cpp)
target_link_libraries(itch-replay PRIVATE itch)
add_executable(bench_parse bench/bench_parse.cpp)
target_link_libraries(bench_parse PRIVATE itch)
add_executable(bench_book bench/bench_book.cpp)
target_link_libraries(bench_book PRIVATE itch)

enable_testing()
add_executable(test_parse tests/test_parse.cpp)
target_link_libraries(test_parse PRIVATE itch)
add_executable(test_book tests/test_book.cpp)
target_link_libraries(test_book PRIVATE itch)
add_executable(test_random tests/test_random.cpp)
target_link_libraries(test_random PRIVATE itch)

add_test(NAME parser COMMAND test_parse)
add_test(NAME book COMMAND test_book)
add_test(NAME random_book COMMAND test_random)
add_test(NAME cli COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.sh
         $<TARGET_FILE:itch-stats> $<TARGET_FILE:itch-slice> $<TARGET_FILE:bench_parse>)
add_test(NAME replay COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_replay.sh
         $<TARGET_FILE:itch-replay> $<TARGET_FILE:bench_book>)

add_executable(test_histogram tests/test_histogram.cpp)
target_include_directories(test_histogram PRIVATE bench)
add_test(NAME histogram COMMAND test_histogram)
