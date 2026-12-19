//
// Created by Mark on 3/1/26.
//

#ifndef INGESTIONLAYER_H
#define INGESTIONLAYER_H

#include "../DataSource/PositionUpdate.h"
#include <cstdint>
#include "functional"
#include <limits>
#include <unordered_map>

struct IngestionConfig {
    std::uint64_t maxOutOfOrderSeconds = 60;
    double maxReasonableSogKnots = 60.0;
};

class IngestionLayer {
public:
    using Callback = std::function<void(const PositionUpdate&)>;
    explicit IngestionLayer(IngestionConfig config = {}) : config_(config) {}

    bool ingest(PositionUpdate update) {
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

    void setCallback(Callback cb) { callback_ = cb; }

private:
    [[nodiscard]] bool isValid(const PositionUpdate& update) const {
        if (update.mmsi == 0) {
            return false;
        }
        if (update.timestamp == 0) {
            return false;
        }
        if (update.lat < -90.0 || update.lat > 90.0) {
            return false;
        }
        if (update.lon < -180.0 || update.lon > 180.0) {
            return false;
        }
        if (update.sog < 0.0 || update.sog > config_.maxReasonableSogKnots) {
            return false;
        }
        return true;
    }

    IngestionConfig config_;
    std::unordered_map<std::uint32_t, std::uint64_t> latest_timestamp_by_mmsi_;
    Callback callback_;
};

#endif //INGESTIONLAYER_H
