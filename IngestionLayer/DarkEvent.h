//
// Created by Mark on 3/5/26.
//

#ifndef DARKEVENT_H
#define DARKEVENT_H
#include <cstdint>

enum class DarkEventPhase {
    Started,
    Ended
};

struct DarkEvent {
    std::uint64_t event_id = 0;
    std::uint32_t mmsi = 0;
    DarkEventPhase phase = DarkEventPhase::Started;
    std::uint64_t start_time = 0;
    std::uint64_t end_time = 0;
    std::uint64_t gap_seconds = 0;
    double start_lat = 0.0;
    double start_lon = 0.0;
    double end_lat = 0.0;
    double end_lon = 0.0;
    double speed_before_loss = 0.0;
    double speed_after_reappearance = 0.0;
    double confidence = 0.0;
    double risk_score = 0.0;
    bool near_port = false;
    bool active = false;
};
#endif //DARKEVENT_H
