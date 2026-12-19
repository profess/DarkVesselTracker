#include "VesselTracker.h"

#include <algorithm>
#include <utility>

namespace {
double clamp01(double value) {
    return std::clamp(value, 0.0, 1.0);
}
constexpr double kMetersPerNauticalMile = 1852.0;
}  // namespace

VesselTracker::VesselTracker(SpatialIndex spatialIndex, DetectionConfig config)
    : config_(config),
      // The reorder buffer already releases pings in order, so ingestion needs no extra slack.
      ingestionLayer_(IngestionConfig{0, 60.0}),
      spatialIndex_(std::move(spatialIndex)) {
    ingestionLayer_.setCallback([this](const PositionUpdate& update) { applyUpdate(update); });
}

bool VesselTracker::updateVessel(const PositionUpdate& update) {
    std::lock_guard<std::mutex> lg(vessels_mutex_);
    if (!ingestionLayer_.isValid(update)) {
        ++stats_.rejected;
        return false;
    }
    if (update.timestamp < latest_ts_.load()) {
        ++stats_.late;  // the stream has already been released past this point
        return false;
    }
    reorder_.push(update);
    max_seen_ts_ = std::max(max_seen_ts_, update.timestamp);
    while (!reorder_.empty() && reorder_.top().timestamp + config_.reorderWindowSeconds <= max_seen_ts_) {
        const PositionUpdate next = reorder_.top();
        reorder_.pop();
        release(next);
    }
    return true;
}

void VesselTracker::release(const PositionUpdate& update) {
    if (!ingestionLayer_.ingest(update)) {
        ++stats_.late;
        return;
    }
    ++stats_.accepted;

    const std::uint64_t watermark = std::max(latest_ts_.load(), update.timestamp);
    latest_ts_.store(watermark);

    // Event-time sweep, run after the ping is applied so a vessel's own gap is handled by
    // gap detection rather than by a sweep.
    if (config_.scanIntervalSeconds > 0) {
        if (next_scan_ts_ == 0) {
            next_scan_ts_ = watermark + config_.scanIntervalSeconds;
        } else if (watermark >= next_scan_ts_) {
            scanLocked(watermark);
            next_scan_ts_ = watermark + config_.scanIntervalSeconds;
        }
    }
}

void VesselTracker::applyUpdate(const PositionUpdate& update) {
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
        return;  // late or duplicate ping: never use it to start or end an event
    }

    const std::uint64_t delta_time = update.timestamp - state.last_timestamp;

    // Port lookups only happen when a gap crosses the threshold, not on every ping.
    if (state.in_dark_event) {
        closeDarkEvent(state, update, spatialIndex_.isNearPort(update.lat, update.lon, config_.nearPortRadiusMeters));
    } else if (delta_time >= config_.darkThresholdSeconds) {
        const bool near_port_now = spatialIndex_.isNearPort(update.lat, update.lon, config_.nearPortRadiusMeters);
        if (shouldStartDarkEvent(state, &update, delta_time, near_port_now)) {
            openDarkEvent(update.mmsi, state, update.timestamp, near_port_now);
            closeDarkEvent(state, update, near_port_now);
        }
    }

    state.previous_timestamp = state.last_timestamp;
    state.previous_lat = state.last_lat;
    state.previous_lon = state.last_lon;
    state.last_timestamp = update.timestamp;
    state.last_lat = update.lat;
    state.last_lon = update.lon;
    state.last_sog = update.sog;
}

void VesselTracker::darkEventScanner(std::uint64_t current_ts) {
    std::lock_guard<std::mutex> lock(vessels_mutex_);
    scanLocked(current_ts);
}

void VesselTracker::scanLocked(std::uint64_t current_ts) {
    for (auto& [mmsi, state] : vessels_) {
        if (state.in_dark_event || state.last_timestamp == 0 || current_ts <= state.last_timestamp) {
            continue;
        }
        const std::uint64_t delta = current_ts - state.last_timestamp;
        if (delta < config_.darkThresholdSeconds) {
            continue;  // cheap check first; the port lookup below is the expensive part
        }
        const bool near_port = spatialIndex_.isNearPort(state.last_lat, state.last_lon, config_.nearPortRadiusMeters);
        if (shouldStartDarkEvent(state, nullptr, delta, near_port)) {
            openDarkEvent(mmsi, state, current_ts, near_port);
        }
    }
}

void VesselTracker::finish() {
    {
        std::lock_guard<std::mutex> lock(vessels_mutex_);
        while (!reorder_.empty()) {
            const PositionUpdate next = reorder_.top();
            reorder_.pop();
            release(next);
        }
        const std::uint64_t ts = latest_ts_.load();
        if (ts != 0) {
            scanLocked(ts);
        }
    }
    queue_.close();
}

void VesselTracker::eventProcessor(const EventSink& sink) {
    DarkEvent ev;
    while (queue_.wait_pop(ev)) {
        sink(ev);
    }
}

bool VesselTracker::tryPopEvent(DarkEvent& event) {
    return queue_.try_pop(event);
}

bool VesselTracker::hasActiveDarkEvent(std::uint32_t mmsi) const {
    std::lock_guard<std::mutex> lock(vessels_mutex_);
    auto it = vessels_.find(mmsi);
    return it != vessels_.end() && it->second.in_dark_event;
}

TrackerStats VesselTracker::stats() const {
    std::lock_guard<std::mutex> lock(vessels_mutex_);
    TrackerStats s = stats_;
    s.vessels = vessels_.size();
    s.stillDark = static_cast<std::uint64_t>(std::count_if(
        vessels_.begin(), vessels_.end(), [](const auto& kv) { return kv.second.in_dark_event; }));
    return s;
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
    const double distance_m = geo::haversineMeters(state.dark_start_lat, state.dark_start_lon, update.lat, update.lon);
    const double implied_knots = gap_seconds > 0
        ? (distance_m / kMetersPerNauticalMile) / (static_cast<double>(gap_seconds) / 3600.0)
        : 0.0;

    const double duration_factor = clamp01(static_cast<double>(gap_seconds) / static_cast<double>(config_.darkThresholdSeconds * 8));
    const double speed_factor = clamp01(std::max(state.dark_start_sog, update.sog) / 15.0);
    const double port_factor = nearPort ? 0.4 : 1.0;
    const double confidence = clamp01((0.6 * duration_factor + 0.4 * speed_factor) * port_factor);
    const double risk = clamp01(0.7 * confidence + 0.3 * speed_factor);

    DarkEvent event;
    event.event_id = state.active_event_id;
    event.mmsi = update.mmsi;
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
    event.distance_km = distance_m / 1000.0;
    event.implied_speed_knots = implied_knots;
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
    ++stats_.eventsStarted;
    queue_.push(buildStartedEvent(mmsi, state, detectionTime, nearPort));
}

void VesselTracker::closeDarkEvent(VesselState& state, const PositionUpdate& update, bool nearPort) {
    DarkEvent event = buildEndedEvent(state, update, nearPort);
    state.in_dark_event = false;
    state.active_event_id = 0;
    state.dark_start_time = 0;
    state.dark_start_lat = 0.0;
    state.dark_start_lon = 0.0;
    state.dark_start_sog = 0.0;
    ++stats_.eventsEnded;
    queue_.push(event);
}

bool VesselTracker::shouldStartDarkEvent(const VesselState& state, const PositionUpdate* reappearance, std::uint64_t deltaSeconds, bool nearPort) const {
    if (deltaSeconds < config_.darkThresholdSeconds) {
        return false;
    }
    const bool vessel_underway = state.last_sog >= config_.minimumOpenWaterSpeedKnots ||
                                 (reappearance != nullptr && reappearance->sog >= config_.minimumOpenWaterSpeedKnots);
    if (!vessel_underway || nearPort) {
        return false;
    }
    return !spatialIndex_.isNearPort(state.last_lat, state.last_lon, config_.nearPortRadiusMeters);
}
