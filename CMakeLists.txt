# HX-Erabu: the file picker. erabucore is the core library, hx-erabu the portal backend, picker UI and hx-pick
cmake_minimum_required(VERSION 3.21)
project(hx-erabu VERSION 0.2.0 LANGUAGES CXX
    DESCRIPTION "File chooser portal backend for KDE")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Concurrent Gui DBus Qml Quick)
qt_standard_project_setup(REQUIRES 6.8)

option(ERABU_BUILD_TESTS "Build the Qt Test suite" ${PROJECT_IS_TOP_LEVEL})
option(ERABU_BUILD_APP "Build the hx-erabu app" ON)
option(ERABU_BUILD_BENCH "Build erabu-viewbench (bench/)" OFF)
# libFuzzer targets (tests/fuzz) with ASan + UBSan over everything; clang only, use with ERABU_BUILD_APP=OFF
option(ERABU_FUZZ "Build the fuzz targets with libFuzzer, ASan and UBSan" OFF)
if(ERABU_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "ERABU_FUZZ needs clang (libFuzzer)")
    endif()
    add_compile_options(-fsanitize=address,undefined,fuzzer-no-link -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
    # the libFuzzer convention: expensive key derivation is cut down so the fuzzers reach the code after it
    add_compile_definitions(FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION)
endif()

if(ERABU_BUILD_TESTS)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    enable_testing()
endif()

add_subdirectory(src/core)

if(ERABU_BUILD_APP)
    include(cmake/HxUiQt.cmake)
    add_subdirectory(src/app)
    if(ERABU_BUILD_BENCH)
        add_subdirectory(bench)
    endif()
endif()

if(ERABU_BUILD_TESTS)
    add_subdirectory(tests)
endif()
