#ifndef DARKEVENT_H
#define DARKEVENT_H

#include <cstdint>

enum class DarkEventPhase {
    Started,  // vessel has been silent longer than the threshold
    Ended     // vessel transmitted again; the gap is now closed
};

struct DarkEvent {
    std::uint64_t event_id = 0;
    std::uint32_t mmsi = 0;
    DarkEventPhase phase = DarkEventPhase::Started;
    std::uint64_t start_time = 0;   // last ping before going dark (epoch s)
    std::uint64_t end_time = 0;     // Started: detection time; Ended: reappearance time
    std::uint64_t gap_seconds = 0;
    double start_lat = 0.0;
    double start_lon = 0.0;
    double end_lat = 0.0;
    double end_lon = 0.0;
    double speed_before_loss = 0.0;         // knots
    double speed_after_reappearance = 0.0;  // knots
    double distance_km = 0.0;               // great-circle distance covered while dark (Ended only)
    double implied_speed_knots = 0.0;       // distance / gap; very high values suggest spoofing
    double confidence = 0.0;
    double risk_score = 0.0;
    bool near_port = false;
    bool active = false;
};

inline const char* toString(DarkEventPhase phase) {
    return phase == DarkEventPhase::Started ? "started" : "ended";
}

#endif  // DARKEVENT_H
