cmake_minimum_required(VERSION 3.31)
project(VesselDetect)

set(CMAKE_CXX_STANDARD 20)

include(FetchContent)

# ---------------------------
# GoogleTest
# ---------------------------
FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
)
FetchContent_MakeAvailable(googletest)
enable_testing()


add_library(DataSource DataSource/CSVDataSource.cpp
        IngestionLayer/VesselTracker.cpp
)

add_executable(VesselDetect main.cpp

)

add_executable(testDataSource
        Test/DataSourceTest.cpp
)

add_executable(testVesselTracker
        Test/VesselTrackerTest.cpp
)


target_link_libraries(VesselDetect PRIVATE DataSource)

target_link_libraries(testDataSource PRIVATE DataSource GTest::gtest_main)
target_link_libraries(testVesselTracker PRIVATE DataSource GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(testDataSource)
gtest_discover_tests(testVesselTracker)
