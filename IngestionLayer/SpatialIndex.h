#ifndef SPATIALINDEX_H
#define SPATIALINDEX_H

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

namespace geo {
constexpr double kEarthRadiusMeters = 6371000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr double kMetersPerDegreeLat = 111320.0;

inline double deg2rad(double deg) { return deg * kPi / 180.0; }

// Great-circle distance in meters.
inline double haversineMeters(double lat1, double lon1, double lat2, double lon2) {
    const double dLat = deg2rad(lat2 - lat1);
    const double dLon = deg2rad(lon2 - lon1);
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
                     std::cos(deg2rad(lat1)) * std::cos(deg2rad(lat2)) *
                     std::sin(dLon / 2) * std::sin(dLon / 2);
    return 2 * kEarthRadiusMeters * std::atan2(std::sqrt(a), std::sqrt(1 - a));
}
}  // namespace geo

// Uniform 1°x1° grid over the globe. A radius query only visits the cells its bounding
// box overlaps (usually 1-4 of 64,800) instead of every port, which turns the per-ping
// "is this near a port?" check from O(ports) into ~O(1).
// Handles the antimeridian (longitude wraps) and widens the search toward the poles,
// where a degree of longitude shrinks.
class SpatialIndex {
public:
    SpatialIndex() : cells_(static_cast<std::size_t>(kLatCells) * kLonCells) {}

    void addPort(double lat, double lon) {
        cells_[cellIndex(latCell(lat), lonCell(lon))].emplace_back(lat, lon);
        ++size_;
    }

    [[nodiscard]] std::size_t size() const { return size_; }

    [[nodiscard]] bool isNearPort(double lat, double lon, double radius_meters) const {
        if (size_ == 0) return false;

        const double dLat = radius_meters / geo::kMetersPerDegreeLat;
        const int latLo = latCell(std::max(-90.0, lat - dLat));
        const int latHi = latCell(std::min(90.0, lat + dLat));

        // Longitude span needed at the most poleward latitude in the search box.
        const double maxAbsLat = std::min(90.0, std::abs(lat) + dLat);
        const double cosLat = std::cos(geo::deg2rad(maxAbsLat));
        const bool allLon = cosLat < 1e-6 || radius_meters / (geo::kMetersPerDegreeLat * cosLat) >= 180.0;
        const double dLon = allLon ? 180.0 : radius_meters / (geo::kMetersPerDegreeLat * cosLat);
        const int lonLo = allLon ? 0 : static_cast<int>(std::floor(lon - dLon)) + 180;
        const int lonHi = allLon ? kLonCells - 1 : static_cast<int>(std::floor(lon + dLon)) + 180;

        for (int la = latLo; la <= latHi; ++la) {
            for (int lo = lonLo; lo <= lonHi; ++lo) {
                const int wrapped = ((lo % kLonCells) + kLonCells) % kLonCells;
                for (const auto& [plat, plon] : cells_[cellIndex(la, wrapped)]) {
                    if (geo::haversineMeters(lat, lon, plat, plon) <= radius_meters) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

private:
    static constexpr int kLatCells = 180;
    static constexpr int kLonCells = 360;

    static int latCell(double lat) {
        return std::min(kLatCells - 1, std::max(0, static_cast<int>(std::floor(lat)) + 90));
    }
    static int lonCell(double lon) {
        const int c = static_cast<int>(std::floor(lon)) + 180;
        return ((c % kLonCells) + kLonCells) % kLonCells;
    }
    static std::size_t cellIndex(int latC, int lonC) {
        return static_cast<std::size_t>(latC) * kLonCells + static_cast<std::size_t>(lonC);
    }

    std::vector<std::vector<std::pair<double, double>>> cells_;
    std::size_t size_ = 0;
};

#endif  // SPATIALINDEX_H
