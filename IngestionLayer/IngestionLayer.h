#ifndef INGESTIONLAYER_H
#define INGESTIONLAYER_H

#include "../DataSource/PositionUpdate.h"

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <utility>

struct IngestionConfig {
    std::uint64_t maxOutOfOrderSeconds = 60;
    double maxReasonableSogKnots = 60.0;
};

// Validates updates and drops pings that arrive too far behind the vessel's newest ping.
class IngestionLayer {
public:
    using Callback = std::function<void(const PositionUpdate&)>;
    explicit IngestionLayer(IngestionConfig config = {}) : config_(config) {}

    bool ingest(const PositionUpdate& update) {
        if (!isValid(update)) {
            return false;
        }

        auto& watermark = latest_timestamp_by_mmsi_[update.mmsi];
        if (watermark != 0 && update.timestamp + config_.maxOutOfOrderSeconds < watermark) {
            return false;
        }
        if (update.timestamp > watermark) {
            watermark = update.timestamp;
        }
        if (!callback_) {
            return false;
        }
        callback_(update);
        return true;
    }

    void setCallback(Callback cb) { callback_ = std::move(cb); }

    [[nodiscard]] bool isValid(const PositionUpdate& update) const {
        return update.mmsi != 0 && update.timestamp != 0 &&
               update.lat >= -90.0 && update.lat <= 90.0 &&
               update.lon >= -180.0 && update.lon <= 180.0 &&
               update.sog >= 0.0 && update.sog <= config_.maxReasonableSogKnots;
    }

private:

    IngestionConfig config_;
    std::unordered_map<std::uint32_t, std::uint64_t> latest_timestamp_by_mmsi_;
    Callback callback_;
};

#endif  // INGESTIONLAYER_H
