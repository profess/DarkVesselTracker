#include <gtest/gtest.h>

#include "../IngestionLayer/VesselTracker.h"

namespace {
DetectionConfig defaultConfig() {
    DetectionConfig config;
    config.darkThresholdSeconds = 300;
    config.nearPortRadiusMeters = 5000.0;
    config.minimumOpenWaterSpeedKnots = 2.0;
    return config;
}
}

TEST(VesselTrackerTest, ReappearanceGapEmitsStartAndEndEvents) {
    SpatialIndex index;
    VesselTracker tracker(index, defaultConfig());

    tracker.updateVessel({111111111, 1000, 15.0, 30.0, 12.0});
    tracker.updateVessel({111111111, 1405, 15.5, 30.5, 11.0});

    DarkEvent started;
    DarkEvent ended;

    ASSERT_TRUE(tracker.tryPopEvent(started));
    ASSERT_TRUE(tracker.tryPopEvent(ended));
    EXPECT_FALSE(tracker.hasActiveDarkEvent(111111111));

    EXPECT_EQ(started.phase, DarkEventPhase::Started);
    EXPECT_EQ(started.mmsi, 111111111u);
    EXPECT_EQ(started.start_time, 1000u);
    EXPECT_EQ(started.end_time, 1405u);
    EXPECT_TRUE(started.active);

    EXPECT_EQ(ended.phase, DarkEventPhase::Ended);
    EXPECT_EQ(ended.mmsi, 111111111u);
    EXPECT_EQ(ended.start_time, 1000u);
    EXPECT_EQ(ended.end_time, 1405u);
    EXPECT_FALSE(ended.active);
}

TEST(VesselTrackerTest, ScannerCreatesActiveDarkEventThatClosesOnReturn) {
    SpatialIndex index;
    VesselTracker tracker(index, defaultConfig());

    tracker.updateVessel({222222222, 2000, -10.0, 42.0, 9.0});
    tracker.darkEventScanner(2405);

    DarkEvent started;
    ASSERT_TRUE(tracker.tryPopEvent(started));
    EXPECT_EQ(started.phase, DarkEventPhase::Started);
    EXPECT_TRUE(started.active);
    EXPECT_TRUE(tracker.hasActiveDarkEvent(222222222));

    tracker.updateVessel({222222222, 2500, -9.5, 42.5, 8.0});

    DarkEvent ended;
    ASSERT_TRUE(tracker.tryPopEvent(ended));
    EXPECT_EQ(ended.phase, DarkEventPhase::Ended);
    EXPECT_FALSE(ended.active);
    EXPECT_FALSE(tracker.hasActiveDarkEvent(222222222));
}

TEST(VesselTrackerTest, NearPortSlowTrafficDoesNotTriggerDarkEvent) {
    SpatialIndex index;
    index.addPort(37.7749, -122.4194);
    VesselTracker tracker(index, defaultConfig());

    tracker.updateVessel({333333333, 3000, 37.7750, -122.4195, 0.4});
    tracker.darkEventScanner(3400);

    DarkEvent event;
    EXPECT_FALSE(tracker.tryPopEvent(event));
    EXPECT_FALSE(tracker.hasActiveDarkEvent(333333333));
}
