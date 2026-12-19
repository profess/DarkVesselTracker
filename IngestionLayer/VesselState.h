//
// Created by Mark on 3/1/26.
//

#ifndef VESSELSTATE_H
#define VESSELSTATE_H

#include "../DataSource/PositionUpdate.h"
#include <cstdint>

struct VesselState {
    std::uint64_t first_timestamp = 0;
    std::uint64_t previous_timestamp = 0;
    std::uint64_t last_timestamp = 0;
    double previous_lat = 0.0;
    double previous_lon = 0.0;
    double last_lat = 0.0;
    double last_lon = 0.0;
    double last_sog = 0.0;
    bool in_dark_event = false;
    std::uint64_t active_event_id = 0;
    std::uint64_t dark_start_time = 0;
    double dark_start_lat = 0.0;
    double dark_start_lon = 0.0;
    double dark_start_sog = 0.0;
};

#endif //VESSELSTATE_H
