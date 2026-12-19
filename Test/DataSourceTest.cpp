#include "DataSource/CSVDataSource.h"
#include "DataSource/PositionUpdate.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {
std::vector<PositionUpdate> readAll(CSVDataSource& source) {
    std::vector<PositionUpdate> updates;
    source.start([&updates](const PositionUpdate& u) { updates.push_back(u); });
    return updates;
}

std::string writeTemp(const std::string& name, const std::string& contents) {
    const std::string path = testing::TempDir() + name;
    std::ofstream(path) << contents;
    return path;
}
}  // namespace

TEST(CSVDataSourceTest, ReadsSampleCSV) {
    CSVDataSource source(std::string(TEST_DATA_DIR) + "/test_data.csv");
    const auto updates = readAll(source);

    ASSERT_EQ(updates.size(), 2u);
    EXPECT_EQ(updates[0].mmsi, 123456789u);
    EXPECT_DOUBLE_EQ(updates[0].lat, 25.12);
    EXPECT_DOUBLE_EQ(updates[0].lon, 54.22);
    EXPECT_DOUBLE_EQ(updates[0].sog, 12.4);
    EXPECT_EQ(updates[0].timestamp, 1772366400u);  // 2026-03-01T12:00:00Z

    EXPECT_EQ(updates[1].mmsi, 987654321u);
    EXPECT_DOUBLE_EQ(updates[1].lat, 26.00);
    EXPECT_DOUBLE_EQ(updates[1].lon, 55.00);
    EXPECT_DOUBLE_EQ(updates[1].sog, 0.0);
    EXPECT_EQ(updates[1].timestamp, 1772366460u);
    EXPECT_EQ(source.rowsRead(), 2u);
    EXPECT_EQ(source.rowsSkipped(), 0u);
}

TEST(CSVDataSourceTest, SkipsMalformedRowsInsteadOfThrowing) {
    const auto path = writeTemp("malformed.csv",
        "MMSI,BaseDateTime,LAT,LON,SOG\n"
        "111,2024-01-01T00:00:00,10.0,20.0,5.0\n"
        ",2024-01-01T00:00:00,10.0,20.0,5.0\n"        // missing MMSI
        "222,not-a-date,10.0,20.0,5.0\n"               // bad timestamp
        "333,2024-01-01T00:00:00,abc,20.0,5.0\n"       // bad latitude
        "444,2024-01-01T00:00:00,95.0,20.0,5.0\n"      // latitude out of range
        "555,2024-01-01T00:00:00,10.0,20.0\n"          // too few columns
        "666,2024-01-01T00:00:00,10.0,20.0,102.3\n"    // implausible speed
        "777,2024-01-01T00:01:00,-10.5,-20.25,0.0\r\n");
    CSVDataSource source(path);
    const auto updates = readAll(source);

    ASSERT_EQ(updates.size(), 2u);
    EXPECT_EQ(updates[0].mmsi, 111u);
    EXPECT_EQ(updates[1].mmsi, 777u);
    EXPECT_DOUBLE_EQ(updates[1].sog, 0.0);
    EXPECT_EQ(source.rowsRead(), 8u);
    EXPECT_EQ(source.rowsSkipped(), 6u);
}

TEST(CSVDataSourceTest, LocatesColumnsByHeaderName) {
    const auto path = writeTemp("reordered.csv",
        "VesselName,SOG,LON,LAT,BaseDateTime,MMSI\n"
        "BOAT,7.5,-70.1,40.2,2024-12-29T00:00:10,368269860\n");
    CSVDataSource source(path);
    const auto updates = readAll(source);

    ASSERT_EQ(updates.size(), 1u);
    EXPECT_EQ(updates[0].mmsi, 368269860u);
    EXPECT_DOUBLE_EQ(updates[0].lat, 40.2);
    EXPECT_DOUBLE_EQ(updates[0].lon, -70.1);
    EXPECT_DOUBLE_EQ(updates[0].sog, 7.5);
}

TEST(CSVDataSourceTest, MissingRequiredColumnThrows) {
    const auto path = writeTemp("nosog.csv", "MMSI,BaseDateTime,LAT,LON\n1,2024-01-01T00:00:00,1,1\n");
    CSVDataSource source(path);
    EXPECT_THROW(readAll(source), std::runtime_error);
}

TEST(CSVDataSourceTest, MissingFileThrows) {
    CSVDataSource source("/definitely/not/a/real/file.csv");
    EXPECT_THROW(readAll(source), std::runtime_error);
}
