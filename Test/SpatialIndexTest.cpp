#include "IngestionLayer/SpatialIndex.h"

#include <gtest/gtest.h>

#include <random>
#include <vector>

TEST(SpatialIndexTest, EmptyIndexIsNeverNearPort) {
    SpatialIndex index;
    EXPECT_FALSE(index.isNearPort(0, 0, 1e7));
}

TEST(SpatialIndexTest, FindsPortWithinRadiusAndRejectsFartherOnes) {
    SpatialIndex index;
    index.addPort(37.7749, -122.4194);  // San Francisco
    EXPECT_TRUE(index.isNearPort(37.80, -122.42, 5000));   // ~2.8 km away
    EXPECT_FALSE(index.isNearPort(37.90, -122.42, 5000));  // ~14 km away
    EXPECT_TRUE(index.isNearPort(37.90, -122.42, 20000));
}

TEST(SpatialIndexTest, SearchesNeighbouringCells) {
    SpatialIndex index;
    index.addPort(10.999, 20.999);  // just inside one grid cell
    EXPECT_TRUE(index.isNearPort(11.001, 21.001, 1000));  // query sits in the diagonal neighbour
}

TEST(SpatialIndexTest, WrapsAcrossTheAntimeridian) {
    SpatialIndex index;
    index.addPort(-17.0, 179.99);
    EXPECT_TRUE(index.isNearPort(-17.0, -179.99, 5000));  // ~2 km away, other side of 180°
}

TEST(SpatialIndexTest, WidensLongitudeSearchNearThePoles) {
    SpatialIndex index;
    index.addPort(89.5, 0.0);
    EXPECT_TRUE(index.isNearPort(89.5, 10.0, 20000));  // ~9.7 km apart despite 10° of longitude
}

TEST(SpatialIndexTest, MatchesBruteForceOnRandomPoints) {
    std::mt19937 rng(42);
    std::uniform_real_distribution<double> lat(-80, 80), lon(-180, 180);
    SpatialIndex index;
    std::vector<std::pair<double, double>> ports;
    for (int i = 0; i < 2000; ++i) {
        ports.emplace_back(lat(rng), lon(rng));
        index.addPort(ports.back().first, ports.back().second);
    }
    for (int q = 0; q < 2000; ++q) {
        const double qlat = lat(rng), qlon = lon(rng);
        const double radius = 50000 + (q % 5) * 50000;
        bool expected = false;
        for (const auto& [plat, plon] : ports) {
            if (geo::haversineMeters(qlat, qlon, plat, plon) <= radius) { expected = true; break; }
        }
        ASSERT_EQ(index.isNearPort(qlat, qlon, radius), expected) << qlat << "," << qlon << " r=" << radius;
    }
}
