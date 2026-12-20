cmake_minimum_required(VERSION 3.20)
project(bbopt CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BB_SANITIZE "Build with the address and undefined behaviour sanitizers" OFF)

# Turn on warnings for both compilers
if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /EHsc)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
    if(BB_SANITIZE)
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

# Every source file except main goes into one library
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
list(REMOVE_ITEM CORE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
add_library(bbcore STATIC ${CORE_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/src/empty.cpp)
target_include_directories(bbcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# The studio finds its page and data here when no other folder is given
target_compile_definitions(bbcore PUBLIC BB_UI_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ui"
                                         BB_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

# The studio runs jobs at the same time
find_package(Threads REQUIRED)
target_link_libraries(bbcore PUBLIC Threads::Threads)

# The studio server needs the socket library on Windows
if(WIN32)
    target_link_libraries(bbcore PUBLIC ws2_32)
endif()

# The command line program
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
    add_executable(bbopt ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp)
    target_link_libraries(bbopt PRIVATE bbcore)
endif()

# One test program per test file, run from the dsa folder so data paths work
enable_testing()
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_*.cpp)
foreach(test_source ${TEST_SOURCES})
    get_filename_component(test_name ${test_source} NAME_WE)
    add_executable(${test_name} ${test_source})
    target_link_libraries(${test_name} PRIVATE bbcore)
    if(TARGET bbopt)
        target_compile_definitions(${test_name} PRIVATE BBOPT_EXE="$<TARGET_FILE:bbopt>")
        add_dependencies(${test_name} bbopt)
    endif()
    add_test(NAME ${test_name} COMMAND ${test_name} WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
endforeach()

# Benchmark programs
file(GLOB BENCH_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/bench/bench_*.cpp)
foreach(bench_source ${BENCH_SOURCES})
    get_filename_component(bench_name ${bench_source} NAME_WE)
    add_executable(${bench_name} ${bench_source})
    target_link_libraries(${bench_name} PRIVATE bbcore)
endforeach()
