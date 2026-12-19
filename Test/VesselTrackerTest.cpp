#include <gtest/gtest.h>

#include "IngestionLayer/VesselTracker.h"

#include <algorithm>
#include <thread>
#include <vector>

namespace {
DetectionConfig defaultConfig() {
    DetectionConfig config;
    config.darkThresholdSeconds = 300;
    config.nearPortRadiusMeters = 5000.0;
    config.minimumOpenWaterSpeedKnots = 2.0;
    config.scanIntervalSeconds = 0;   // tests drive sweeps explicitly unless noted
    config.reorderWindowSeconds = 0;  // release pings immediately unless noted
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

TEST(VesselTrackerTest, EndedEventReportsDistanceAndImpliedSpeed) {
    VesselTracker tracker(SpatialIndex{}, defaultConfig());
    tracker.updateVessel({444444444, 0 + 1000, 0.0, 0.0, 10.0});
    tracker.updateVessel({444444444, 3600 + 1000, 0.0, 1.0, 10.0});  // 1 degree of longitude at the equator, 1 hour later

    DarkEvent started, ended;
    ASSERT_TRUE(tracker.tryPopEvent(started));
    ASSERT_TRUE(tracker.tryPopEvent(ended));
    EXPECT_NEAR(ended.distance_km, 111.19, 0.1);
    EXPECT_NEAR(ended.implied_speed_knots, 60.04, 0.1);  // 111.19 km / 1.852 km per nm / 1 h
    EXPECT_EQ(ended.gap_seconds, 3600u);
    EXPECT_EQ(started.event_id, ended.event_id);
}

TEST(VesselTrackerTest, ShortGapsAndSlowVesselsAreIgnored) {
    VesselTracker tracker(SpatialIndex{}, defaultConfig());
    tracker.updateVessel({555555555, 1000, 10.0, 10.0, 12.0});
    tracker.updateVessel({555555555, 1200, 10.0, 10.1, 12.0});  // 200 s < 300 s threshold
    tracker.updateVessel({666666666, 1000, 20.0, 20.0, 0.3});
    tracker.updateVessel({666666666, 5000, 20.0, 20.0, 0.2});   // long gap, but drifting at anchor

    DarkEvent event;
    EXPECT_FALSE(tracker.tryPopEvent(event));
}

TEST(VesselTrackerTest, GapThatEndsInPortIsIgnored) {
    SpatialIndex index;
    index.addPort(51.95, 4.14);  // Rotterdam
    VesselTracker tracker(index, defaultConfig());
    tracker.updateVessel({777777777, 1000, 52.5, 3.0, 14.0});   // open water
    tracker.updateVessel({777777777, 9000, 51.95, 4.15, 3.0});  // next ping is at the port

    DarkEvent event;
    EXPECT_FALSE(tracker.tryPopEvent(event));
}

TEST(VesselTrackerTest, OutOfOrderPingsAreRejectedAndNeverOpenEvents) {
    VesselTracker tracker(SpatialIndex{}, defaultConfig());
    EXPECT_TRUE(tracker.updateVessel({888888888, 10000, 1.0, 1.0, 10.0}));
    EXPECT_FALSE(tracker.updateVessel({888888888, 2000, 1.0, 1.0, 10.0}));  // 8000 s in the past
    EXPECT_FALSE(tracker.updateVessel({888888888, 9990, 1.0, 1.0, 10.0}));  // older than the release point
    EXPECT_FALSE(tracker.updateVessel({0, 10000, 1.0, 1.0, 10.0}));         // invalid MMSI
    EXPECT_FALSE(tracker.updateVessel({888888888, 10001, 1.0, 1.0, 75.0})); // implausible speed

    DarkEvent event;
    EXPECT_FALSE(tracker.tryPopEvent(event));
    const TrackerStats s = tracker.stats();
    EXPECT_EQ(s.accepted, 1u);
    EXPECT_EQ(s.late, 2u);
    EXPECT_EQ(s.rejected, 2u);
}

TEST(VesselTrackerTest, EventTimeSweepFlagsSilentVesselWithoutManualScan) {
    DetectionConfig config = defaultConfig();
    config.scanIntervalSeconds = 60;
    VesselTracker tracker(SpatialIndex{}, config);

    tracker.updateVessel({101010101, 1000, 5.0, 5.0, 11.0});  // goes silent after this
    for (std::uint64_t t = 1000; t <= 2000; t += 30) {
        tracker.updateVessel({202020202, t, 6.0, 6.0, 11.0});  // other traffic advances event time
    }

    EXPECT_TRUE(tracker.hasActiveDarkEvent(101010101));
    EXPECT_FALSE(tracker.hasActiveDarkEvent(202020202));
    DarkEvent started;
    ASSERT_TRUE(tracker.tryPopEvent(started));
    EXPECT_EQ(started.mmsi, 101010101u);
    EXPECT_EQ(started.start_time, 1000u);
    EXPECT_GE(started.gap_seconds, 300u);
}

TEST(VesselTrackerTest, FinishFlagsVesselsStillSilentAndStopsTheConsumer) {
    VesselTracker tracker(SpatialIndex{}, defaultConfig());
    std::vector<DarkEvent> seen;
    std::thread consumer([&] { tracker.eventProcessor([&](const DarkEvent& e) { seen.push_back(e); }); });

    tracker.updateVessel({303030303, 1000, 5.0, 5.0, 11.0});
    tracker.updateVessel({404040404, 1000, 6.0, 6.0, 11.0});
    tracker.updateVessel({404040404, 2000, 6.0, 6.01, 11.0});  // closes its own gap (start+end)
    tracker.finish();
    consumer.join();  // returns only because finish() closed the queue

    ASSERT_EQ(seen.size(), 3u);
    EXPECT_EQ(seen[2].mmsi, 303030303u);
    EXPECT_EQ(seen[2].phase, DarkEventPhase::Started);
    const TrackerStats s = tracker.stats();
    EXPECT_EQ(s.eventsStarted, 2u);
    EXPECT_EQ(s.eventsEnded, 1u);
    EXPECT_EQ(s.stillDark, 1u);
    EXPECT_EQ(s.vessels, 2u);
}

namespace {
std::vector<DarkEvent> runFeed(const std::vector<PositionUpdate>& feed, std::uint64_t reorderWindow) {
    DetectionConfig config = defaultConfig();
    config.reorderWindowSeconds = reorderWindow;
    config.scanIntervalSeconds = 120;
    VesselTracker tracker(SpatialIndex{}, config);
    for (const auto& u : feed) tracker.updateVessel(u);
    tracker.finish();
    std::vector<DarkEvent> events;
    DarkEvent e;
    while (tracker.tryPopEvent(e)) events.push_back(e);
    return events;
}
}  // namespace

TEST(VesselTrackerTest, ReorderBufferMakesJitteredFeedMatchSortedFeed) {
    // Three vessels pinging every 60 s; vessel 1 goes dark from t=2000 to t=4000.
    std::vector<PositionUpdate> sorted;
    for (std::uint64_t t = 1000; t <= 6000; t += 60) {
        for (std::uint32_t mmsi = 1; mmsi <= 3; ++mmsi) {
            if (mmsi == 1 && t > 2000 && t < 4000) continue;
            sorted.push_back({mmsi, t, 10.0 + mmsi, 20.0 + t * 1e-4, 12.0});
        }
    }
    // Deliver the same pings with up to ~4 minutes of jitter, the way receiver batching does.
    std::vector<PositionUpdate> jittered = sorted;
    for (std::size_t i = 0; i + 9 < jittered.size(); i += 10) {
        std::reverse(jittered.begin() + static_cast<long>(i), jittered.begin() + static_cast<long>(i) + 10);
    }

    const auto expected = runFeed(sorted, 0);
    const auto withBuffer = runFeed(jittered, 600);

    ASSERT_EQ(expected.size(), 2u);  // one Started + Ended pair for vessel 1
    ASSERT_EQ(withBuffer.size(), expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        EXPECT_EQ(withBuffer[i].mmsi, expected[i].mmsi);
        EXPECT_EQ(withBuffer[i].phase, expected[i].phase);
        EXPECT_EQ(withBuffer[i].start_time, expected[i].start_time);
        EXPECT_EQ(withBuffer[i].end_time, expected[i].end_time);
    }
}

#include "DataSource/CSVDataSource.h"
#include "PortLoading/PortLoader.h"

// End-to-end on a 5,365-row slice of the NOAA 2024-12-29 feed (15 vessels, kept in the
// file's original, partly out-of-order row order) with the real port list.
TEST(VesselTrackerTest, EndToEndOnRealAisSample) {
    SpatialIndex ports;
    ASSERT_GT(PortLoader::loadPortsFromCSV(std::string(SAMPLE_DATA_DIR) + "/port_dataset.csv", ports), 3000u);

    CSVDataSource source(std::string(SAMPLE_DATA_DIR) + "/sample_ais.csv");
    std::vector<PositionUpdate> pings;
    source.start([&](const PositionUpdate& u) { pings.push_back(u); });
    std::stable_sort(pings.begin(), pings.end(),
                     [](const PositionUpdate& a, const PositionUpdate& b) { return a.timestamp < b.timestamp; });

    DetectionConfig config;
    config.darkThresholdSeconds = 3600;
    config.reorderWindowSeconds = 0;
    VesselTracker tracker(std::move(ports), config);
    for (const auto& u : pings) tracker.updateVessel(u);
    tracker.finish();

    std::vector<DarkEvent> ended;
    DarkEvent e;
    while (tracker.tryPopEvent(e)) {
        if (e.phase == DarkEventPhase::Ended) ended.push_back(e);
    }

    const TrackerStats s = tracker.stats();
    EXPECT_EQ(s.accepted, 5365u);
    EXPECT_EQ(s.vessels, 15u);
    EXPECT_EQ(s.eventsStarted, 10u);
    EXPECT_EQ(s.eventsEnded, 6u);
    EXPECT_EQ(s.stillDark, 4u);

    // MMSI 563208800 goes dark in the Gulf of Mexico for ~20 h and reappears ~487 km away.
    const auto longest = std::max_element(ended.begin(), ended.end(),
        [](const DarkEvent& a, const DarkEvent& b) { return a.gap_seconds < b.gap_seconds; });
    ASSERT_NE(longest, ended.end());
    EXPECT_EQ(longest->mmsi, 563208800u);
    EXPECT_NEAR(longest->distance_km, 486.9, 0.5);
    EXPECT_FALSE(longest->near_port);
}
