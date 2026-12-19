//
// Created by Mark on 3/1/26.
//

#ifndef VESSELTRACKER_H
#define VESSELTRACKER_H
#include "VesselState.h"
#include "SpatialIndex.h"
#include <unordered_map>
#include <cstdint>
#include <mutex>
#include <thread>
#include "EventQueue/ConcurrentQueue.h"
#include "DarkEvent.h"
#include "IngestionLayer.h"
#include <atomic>

inline std::uint64_t DEFAULT_DARK_THRESHOLD = 1800;

struct DetectionConfig {
    std::uint64_t darkThresholdSeconds = DEFAULT_DARK_THRESHOLD;
    double nearPortRadiusMeters = 10000.0;
    double minimumOpenWaterSpeedKnots = 2.0;
};

class VesselTracker {
public:
    explicit VesselTracker(SpatialIndex spatialIndex, DetectionConfig config = {});

    void updateVessel(const PositionUpdate&);
    void reviewDarkEvents(std::uint64_t);
    void stop();
    bool tryPopEvent(DarkEvent& event);
    bool hasActiveDarkEvent(std::uint32_t mmsi) const;

    void darkEventScanner(uint64_t timestamp);
    void eventProcessor();
    void monitorLoop();

private:
    DarkEvent buildStartedEvent(std::uint32_t mmsi, const VesselState& state, std::uint64_t detectionTime, bool nearPort) const;
    DarkEvent buildEndedEvent(const VesselState& state, const PositionUpdate& update, bool nearPort) const;
    void openDarkEvent(std::uint32_t mmsi, VesselState& state, std::uint64_t detectionTime, bool nearPort);
    void closeDarkEvent(VesselState& state, const PositionUpdate& update, bool nearPort);
    bool shouldStartDarkEvent(const VesselState& state, const PositionUpdate* reappearance, std::uint64_t deltaSeconds, bool nearPort) const;

    std::unordered_map<std::uint32_t, VesselState> vessels_;
    DetectionConfig config_;
    IngestionLayer ingestionLayer_;
    SpatialIndex spatialIndex_;
    mutable std::mutex vessels_mutex_;
    ConcurrentQueue<DarkEvent> queue_;
    std::atomic<bool> running{true};
    std::atomic<uint64_t> latest_ts_{0};
    std::atomic<std::uint64_t> next_event_id_{1};
};



#endif //VESSELTRACKER_H
