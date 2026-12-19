#include "CSVDataSource.h"

#include "Timestamp.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace {

enum Column { kMmsi, kTime, kLat, kLon, kSog, kColumnCount };

void splitFields(std::string_view line, std::size_t maxFields, std::vector<std::string_view>& fields) {
    fields.clear();
    std::size_t pos = 0;
    while (fields.size() < maxFields) {
        const std::size_t comma = line.find(',', pos);
        if (comma == std::string_view::npos) {
            fields.push_back(line.substr(pos));
            break;
        }
        fields.push_back(line.substr(pos, comma - pos));
        pos = comma + 1;
    }
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.remove_suffix(1);
    while (!s.empty() && s.front() == ' ') s.remove_prefix(1);
    return s;
}

bool parseDouble(std::string_view field, double& out) {
    if (field.empty()) return false;
    // strtod needs a terminator; the field is followed by ',' or '\0' inside the line buffer,
    // both of which stop the parse, so we only have to check that the whole field was consumed.
    char* end = nullptr;
    out = std::strtod(field.data(), &end);
    return end == field.data() + field.size();
}

bool parseUint32(std::string_view field, std::uint32_t& out) {
    const auto [ptr, ec] = std::from_chars(field.data(), field.data() + field.size(), out);
    return ec == std::errc{} && ptr == field.data() + field.size();
}

}  // namespace

CSVDataSource::CSVDataSource(std::string filepath) : filepath_(std::move(filepath)) {}

void CSVDataSource::start(UpdateCallback callback) {
    std::ifstream file(filepath_);
    if (!file.is_open()) {
        throw std::runtime_error("Failed to open AIS file: " + filepath_);
    }

    std::string line;
    if (!std::getline(file, line)) {
        return;  // empty file
    }

    // Map required columns from the header.
    std::array<std::size_t, kColumnCount> idx{};
    idx.fill(std::string_view::npos);
    constexpr std::array<std::string_view, kColumnCount> names{"MMSI", "BaseDateTime", "LAT", "LON", "SOG"};
    std::vector<std::string_view> fields;
    splitFields(line, 1024, fields);
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto name = trim(fields[i]);
        for (std::size_t c = 0; c < kColumnCount; ++c) {
            if (name == names[c]) idx[c] = i;
        }
    }
    for (std::size_t c = 0; c < kColumnCount; ++c) {
        if (idx[c] == std::string_view::npos) {
            throw std::runtime_error("AIS file is missing required column: " + std::string(names[c]));
        }
    }
    const std::size_t neededFields = *std::max_element(idx.begin(), idx.end()) + 1;

    while (std::getline(file, line)) {
        ++rows_read_;
        splitFields(line, neededFields, fields);
        if (fields.size() < neededFields) {
            ++rows_skipped_;
            continue;
        }

        PositionUpdate update{};
        const auto ts = timestamp::parseIso8601(trim(fields[idx[kTime]]));
        const bool ok = parseUint32(trim(fields[idx[kMmsi]]), update.mmsi) && ts.has_value() &&
                        parseDouble(trim(fields[idx[kLat]]), update.lat) &&
                        parseDouble(trim(fields[idx[kLon]]), update.lon) &&
                        parseDouble(trim(fields[idx[kSog]]), update.sog);
        if (!ok || update.lat < -90 || update.lat > 90 || update.lon < -180 || update.lon > 180 ||
            update.sog < 0 || update.sog > 60) {
            ++rows_skipped_;
            continue;
        }
        update.timestamp = *ts;
        callback(update);
    }
}
