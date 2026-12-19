cmake_minimum_required(VERSION 3.20)
project(DarkVesselTracker LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

find_package(Threads REQUIRED)

add_library(vessel_core
        DataSource/CSVDataSource.cpp
        IngestionLayer/VesselTracker.cpp
)
target_include_directories(vessel_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(vessel_core PUBLIC Threads::Threads)
if(MSVC)
    target_compile_options(vessel_core PRIVATE /W4)
else()
    target_compile_options(vessel_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(vessel_detect main.cpp)
target_link_libraries(vessel_detect PRIVATE vessel_core)

include(CTest)
if(BUILD_TESTING)
    include(FetchContent)
    FetchContent_Declare(
            googletest
            URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.zip
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    add_executable(vessel_tests
            Test/ConcurrentQueueTest.cpp
            Test/DataSourceTest.cpp
            Test/SpatialIndexTest.cpp
            Test/TimestampTest.cpp
            Test/VesselTrackerTest.cpp
    )
    target_link_libraries(vessel_tests PRIVATE vessel_core GTest::gtest_main)
    target_compile_definitions(vessel_tests PRIVATE
            TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Test"
            SAMPLE_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

    include(GoogleTest)
    gtest_discover_tests(vessel_tests)
endif()

add_executable(port_lookup_bench EXCLUDE_FROM_ALL bench/port_lookup_bench.cpp)
target_link_libraries(port_lookup_bench PRIVATE vessel_core)
