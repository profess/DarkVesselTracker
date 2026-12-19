#ifndef TIMESTAMP_H
#define TIMESTAMP_H

#include <cstdint>
#include <optional>
#include <string_view>

namespace timestamp {

// Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's algorithm).
constexpr std::int64_t daysFromCivil(std::int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

// Parses "YYYY-MM-DDTHH:MM:SS" (the AIS BaseDateTime format) as UTC epoch seconds.
// Hand-rolled because std::get_time + timegm costs more than the rest of the row parse combined.
inline std::optional<std::uint64_t> parseIso8601(std::string_view s) {
    if (s.size() < 19 || s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != ' ') ||
        s[13] != ':' || s[16] != ':') {
        return std::nullopt;
    }
    auto num = [&](std::size_t pos, std::size_t len, unsigned& out) {
        out = 0;
        for (std::size_t i = pos; i < pos + len; ++i) {
            const char c = s[i];
            if (c < '0' || c > '9') return false;
            out = out * 10 + static_cast<unsigned>(c - '0');
        }
        return true;
    };
    unsigned year, month, day, hour, minute, second;
    if (!num(0, 4, year) || !num(5, 2, month) || !num(8, 2, day) ||
        !num(11, 2, hour) || !num(14, 2, minute) || !num(17, 2, second)) {
        return std::nullopt;
    }
    if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour > 23 || minute > 59 || second > 60) {
        return std::nullopt;
    }
    const std::int64_t days = daysFromCivil(year, month, day);
    return static_cast<std::uint64_t>(days * 86400 + hour * 3600 + minute * 60 + second);
}

}  // namespace timestamp

#endif  // TIMESTAMP_H
