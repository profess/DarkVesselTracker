//
// Created by Mark on 3/1/26.
//

#include "VesselTracker.h"
#include <iostream>
#include <algorithm>
#include <utility>

namespace {
double clamp01(double value) {
    return std::clamp(value, 0.0, 1.0);
}
}

VesselTracker::VesselTracker(SpatialIndex spatialIndex, DetectionConfig config)
    : config_(config), ingestionLayer_({}), spatialIndex_(std::move(spatialIndex)) {
    ingestionLayer_.setCallback([this](const PositionUpdate& update) {
        std::lock_guard<std::mutex> lg(vessels_mutex_);
        auto [it, inserted] = vessels_.try_emplace(update.mmsi);
        VesselState& state = it->second;

        if (inserted) {
            state.first_timestamp = update.timestamp;
            state.previous_timestamp = update.timestamp;
            state.last_timestamp = update.timestamp;
            state.previous_lat = update.lat;
            state.previous_lon = update.lon;
            state.last_lat = update.lat;
            state.last_lon = update.lon;
            state.last_sog = update.sog;
            return;
        }

        if (update.timestamp <= state.last_timestamp) {
            return;
        }

        const std::uint64_t delta_time = update.timestamp - state.last_timestamp;
        const bool near_port_now = spatialIndex_.isNearPort(update.lat, update.lon, config_.nearPortRadiusMeters);

        if (state.in_dark_event) {
            closeDarkEvent(state, update, near_port_now);
        } else if (shouldStartDarkEvent(state, &update, delta_time, near_port_now)) {
            openDarkEvent(update.mmsi, state, update.timestamp, near_port_now);
            closeDarkEvent(state, update, near_port_now);
        }

        state.previous_timestamp = state.last_timestamp;
        state.previous_lat = state.last_lat;
        state.previous_lon = state.last_lon;
        state.last_timestamp = update.timestamp;
        state.last_lat = update.lat;
        state.last_lon = update.lon;
        state.last_sog = update.sog;
    });
}

void VesselTracker::updateVessel(const PositionUpdate& update) {
    if (ingestionLayer_.ingest(update)) {
        latest_ts_.store(std::max(latest_ts_.load(), update.timestamp));
    }
}

void VesselTracker::reviewDarkEvents(uint64_t ts) {
    std::lock_guard<std::mutex> lock(vessels_mutex_);
    std::size_t darkEventCount = 0;
    for (const auto& [mmsi, state] : vessels_) {
        if (state.in_dark_event) {
            ++darkEventCount;
            std::cout << "[ACTIVE DARK EVENT] MMSI=" << mmsi
                      << " started=" << state.dark_start_time
                      << " last_position=" << state.last_lat << "," << state.last_lon
                      << '\n';
        } else if (ts > state.last_timestamp) {
            const bool near_port = spatialIndex_.isNearPort(state.last_lat, state.last_lon, config_.nearPortRadiusMeters);
            if (!shouldStartDarkEvent(state, nullptr, ts - state.last_timestamp, near_port)) {
                continue;
            }
            std::cout << "[AT RISK] MMSI=" << mmsi
                      << " silent_for=" << (ts - state.last_timestamp)
                      << "s last_position=" << state.last_lat << "," << state.last_lon
                      << '\n';
        }
    }
    std::cout << "Total Active Dark Events: " << darkEventCount << std::endl;
}


void VesselTracker::darkEventScanner(uint64_t current_ts)
{
    std::lock_guard<std::mutex> lock(vessels_mutex_);

    for (auto& [mmsi, state] : vessels_) {
        if (state.in_dark_event || state.last_timestamp == 0 || current_ts <= state.last_timestamp) {
            continue;
        }

        const std::uint64_t delta = current_ts - state.last_timestamp;
        const bool near_port = spatialIndex_.isNearPort(state.last_lat, state.last_lon, config_.nearPortRadiusMeters);

        if (shouldStartDarkEvent(state, nullptr, delta, near_port)) {
            openDarkEvent(mmsi, state, current_ts, near_port);
        }
    }
}


void VesselTracker::monitorLoop() {
    while (running.load()) {
        const uint64_t now = latest_ts_.load();
        if (now != 0) {
            darkEventScanner(now);
        }
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}

void VesselTracker::eventProcessor()
{
    while (running.load() || !queue_.empty()) {
        DarkEvent ev;
        if (queue_.try_pop(ev)) {
            const char* phase = ev.phase == DarkEventPhase::Started ? "STARTED" : "ENDED";
            std::cout << "[DARK EVENT " << phase << "] "
                      << "event_id=" << ev.event_id
                      << " mmsi=" << ev.mmsi
                      << " start=" << ev.start_time
                      << " end=" << ev.end_time
                      << " gap=" << ev.gap_seconds
                      << " confidence=" << ev.confidence
                      << " risk=" << ev.risk_score
                      << " near_port=" << ev.near_port
                      << '\n';
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }
}

void VesselTracker::stop() {
    running = false;
}

bool VesselTracker::tryPopEvent(DarkEvent& event) {
    return queue_.try_pop(event);
}

bool VesselTracker::hasActiveDarkEvent(std::uint32_t mmsi) const {
    std::lock_guard<std::mutex> lock(vessels_mutex_);
    auto it = vessels_.find(mmsi);
    return it != vessels_.end() && it->second.in_dark_event;
}

DarkEvent VesselTracker::buildStartedEvent(std::uint32_t mmsi, const VesselState& state, std::uint64_t detectionTime, bool nearPort) const {
    const std::uint64_t gap_seconds = detectionTime - state.last_timestamp;
    const double duration_factor = clamp01(static_cast<double>(gap_seconds) / static_cast<double>(config_.darkThresholdSeconds * 6));
    const double speed_factor = clamp01(state.last_sog / 15.0);
    const double port_factor = nearPort ? 0.2 : 1.0;
    const double confidence = clamp01((0.55 * duration_factor + 0.45 * speed_factor) * port_factor);
    const double risk = clamp01(0.6 * confidence + 0.4 * speed_factor);

    DarkEvent event;
    event.event_id = state.active_event_id;
    event.mmsi = mmsi;
    event.phase = DarkEventPhase::Started;
    event.start_time = state.last_timestamp;
    event.end_time = detectionTime;
    event.gap_seconds = gap_seconds;
    event.start_lat = state.last_lat;
    event.start_lon = state.last_lon;
    event.end_lat = state.last_lat;
    event.end_lon = state.last_lon;
    event.speed_before_loss = state.last_sog;
    event.confidence = confidence;
    event.risk_score = risk;
    event.near_port = nearPort;
    event.active = true;
    return event;
}

DarkEvent VesselTracker::buildEndedEvent(const VesselState& state, const PositionUpdate& update, bool nearPort) const {
    const std::uint64_t gap_seconds = update.timestamp - state.dark_start_time;
    const double duration_factor = clamp01(static_cast<double>(gap_seconds) / static_cast<double>(config_.darkThresholdSeconds * 8));
    const double speed_factor = clamp01(std::max(state.dark_start_sog, update.sog) / 15.0);
    const double port_factor = nearPort ? 0.4 : 1.0;
    const double confidence = clamp01((0.6 * duration_factor + 0.4 * speed_factor) * port_factor);
    const double risk = clamp01(0.7 * confidence + 0.3 * speed_factor);

    DarkEvent event;
    event.event_id = state.active_event_id;
    event.mmsi = 0;
    event.phase = DarkEventPhase::Ended;
    event.start_time = state.dark_start_time;
    event.end_time = update.timestamp;
    event.gap_seconds = gap_seconds;
    event.start_lat = state.dark_start_lat;
    event.start_lon = state.dark_start_lon;
    event.end_lat = update.lat;
    event.end_lon = update.lon;
    event.speed_before_loss = state.dark_start_sog;
    event.speed_after_reappearance = update.sog;
    event.confidence = confidence;
    event.risk_score = risk;
    event.near_port = nearPort;
    event.active = false;
    return event;
}

void VesselTracker::openDarkEvent(std::uint32_t mmsi, VesselState& state, std::uint64_t detectionTime, bool nearPort) {
    state.in_dark_event = true;
    state.active_event_id = next_event_id_.fetch_add(1);
    state.dark_start_time = state.last_timestamp;
    state.dark_start_lat = state.last_lat;
    state.dark_start_lon = state.last_lon;
    state.dark_start_sog = state.last_sog;
    queue_.push(buildStartedEvent(mmsi, state, detectionTime, nearPort));
}

void VesselTracker::closeDarkEvent(VesselState& state, const PositionUpdate& update, bool nearPort) {
    DarkEvent event = buildEndedEvent(state, update, nearPort);
    event.mmsi = update.mmsi;
    state.in_dark_event = false;
    state.active_event_id = 0;
    state.dark_start_time = 0;
    state.dark_start_lat = 0.0;
    state.dark_start_lon = 0.0;
    state.dark_start_sog = 0.0;
    queue_.push(event);
}

bool VesselTracker::shouldStartDarkEvent(const VesselState& state, const PositionUpdate* reappearance, std::uint64_t deltaSeconds, bool nearPort) const {
    if (deltaSeconds < config_.darkThresholdSeconds) {
        return false;
    }
    const bool vessel_underway = state.last_sog >= config_.minimumOpenWaterSpeedKnots ||
                                 (reappearance != nullptr && reappearance->sog >= config_.minimumOpenWaterSpeedKnots);
    if (!vessel_underway) {
        return false;
    }

    const bool near_previous_port = spatialIndex_.isNearPort(state.last_lat, state.last_lon, config_.nearPortRadiusMeters);
    return !near_previous_port && !nearPort;
}
