#ifndef VESSELTRACKER_H
#define VESSELTRACKER_H

#include "DarkEvent.h"
#include "EventQueue/ConcurrentQueue.h"
#include "IngestionLayer.h"
#include "SpatialIndex.h"
#include "VesselState.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <queue>
#include <unordered_map>
#include <vector>

inline constexpr std::uint64_t DEFAULT_DARK_THRESHOLD = 1800;

struct DetectionConfig {
    std::uint64_t darkThresholdSeconds = DEFAULT_DARK_THRESHOLD;
    double nearPortRadiusMeters = 10000.0;
    double minimumOpenWaterSpeedKnots = 2.0;
    // How often (in *event* time) to sweep for vessels that stopped transmitting.
    // 0 disables automatic sweeps; call darkEventScanner() yourself.
    std::uint64_t scanIntervalSeconds = 300;
    // Real AIS feeds are only roughly time-ordered (the same vessel's pings can arrive
    // ~20 min apart out of order). Pings are held in a min-heap for this long and released
    // in timestamp order; pings older than that are dropped as late.
    std::uint64_t reorderWindowSeconds = 1800;
};

struct TrackerStats {
    std::uint64_t accepted = 0;
    std::uint64_t rejected = 0;  // failed validation
    std::uint64_t late = 0;      // arrived after the reorder window had already moved past them
    std::uint64_t vessels = 0;
    std::uint64_t eventsStarted = 0;
    std::uint64_t eventsEnded = 0;
    std::uint64_t stillDark = 0;
};

// Keeps the last known state for every vessel (keyed by MMSI) and emits DarkEvents to a
// thread-safe queue:
//   * Gap detection: when a ping arrives more than darkThresholdSeconds after the
//     previous one, a Started + Ended pair is emitted for the gap.
//   * Silence detection: a sweep at the event-time watermark opens a Started event for
//     vessels that have gone quiet; their next ping emits the matching Ended event.
// Gaps that start or end inside a port, or where the vessel was not underway, are ignored.
//
// Time is driven by the data (event time), not the wall clock, so replaying a file gives
// the same events no matter how fast it is read.
class VesselTracker {
public:
    using EventSink = std::function<void(const DarkEvent&)>;

    explicit VesselTracker(SpatialIndex spatialIndex, DetectionConfig config = {});

    // Buffers one ping. Returns false if it was rejected (invalid, or too late to reorder).
    bool updateVessel(const PositionUpdate& update);

    // Opens Started events for every vessel silent for longer than the threshold at current_ts.
    void darkEventScanner(std::uint64_t current_ts);

    // End of input: flushes the reorder buffer, runs a final sweep at the watermark, and closes the event queue so
    // eventProcessor() returns once every event has been handled.
    void finish();

    // Consumer loop: blocks on the queue and hands each event to sink until finish().
    void eventProcessor(const EventSink& sink);

    bool tryPopEvent(DarkEvent& event);
    [[nodiscard]] bool hasActiveDarkEvent(std::uint32_t mmsi) const;
    [[nodiscard]] TrackerStats stats() const;
    // Event time of the newest ping released from the reorder buffer.
    [[nodiscard]] std::uint64_t watermark() const { return latest_ts_.load(); }

private:
    void release(const PositionUpdate& update);
    void applyUpdate(const PositionUpdate& update);
    DarkEvent buildStartedEvent(std::uint32_t mmsi, const VesselState& state, std::uint64_t detectionTime, bool nearPort) const;
    DarkEvent buildEndedEvent(const VesselState& state, const PositionUpdate& update, bool nearPort) const;
    void openDarkEvent(std::uint32_t mmsi, VesselState& state, std::uint64_t detectionTime, bool nearPort);
    void closeDarkEvent(VesselState& state, const PositionUpdate& update, bool nearPort);
    bool shouldStartDarkEvent(const VesselState& state, const PositionUpdate* reappearance, std::uint64_t deltaSeconds, bool nearPort) const;
    void scanLocked(std::uint64_t current_ts);

    DetectionConfig config_;
    IngestionLayer ingestionLayer_;
    SpatialIndex spatialIndex_;
    std::unordered_map<std::uint32_t, VesselState> vessels_;
    mutable std::mutex vessels_mutex_;
    ConcurrentQueue<DarkEvent> queue_;
    std::atomic<std::uint64_t> latest_ts_{0};
    std::atomic<std::uint64_t> next_event_id_{1};
    std::uint64_t next_scan_ts_ = 0;
    std::uint64_t max_seen_ts_ = 0;
    struct LaterFirst {
        bool operator()(const PositionUpdate& a, const PositionUpdate& b) const { return a.timestamp > b.timestamp; }
    };
    std::priority_queue<PositionUpdate, std::vector<PositionUpdate>, LaterFirst> reorder_;
    TrackerStats stats_;
};

#endif  // VESSELTRACKER_H
