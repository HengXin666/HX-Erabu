# HX-Erabu: the file picker. erabucore is the core library, hx-erabu the portal backend, picker UI and hx-pick
cmake_minimum_required(VERSION 3.21)
project(hx-erabu VERSION 0.1.0 LANGUAGES CXX
    DESCRIPTION "File chooser portal backend for KDE")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Concurrent Gui DBus Qml Quick)
qt_standard_project_setup(REQUIRES 6.8)

option(ERABU_BUILD_TESTS "Build the Qt Test suite" ${PROJECT_IS_TOP_LEVEL})
option(ERABU_BUILD_APP "Build the hx-erabu app" ON)
option(ERABU_BUILD_BENCH "Build erabu-viewbench (bench/)" OFF)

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
