// Compares the grid SpatialIndex against the original linear scan over every port,
// using real ping positions from an AIS file.
//   usage: port_lookup_bench <ais.csv> [ports.csv] [max_pings]
#include "DataSource/CSVDataSource.h"
#include "IngestionLayer/SpatialIndex.h"
#include "PortLoading/PortLoader.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace {
struct LinearIndex {
    std::vector<std::pair<double, double>> ports;
    bool isNearPort(double lat, double lon, double r) const {
        for (const auto& [plat, plon] : ports)
            if (geo::haversineMeters(lat, lon, plat, plon) <= r) return true;
        return false;
    }
};

template <typename Index>
std::pair<double, std::size_t> run(const Index& idx, const std::vector<PositionUpdate>& pings) {
    const auto t0 = std::chrono::steady_clock::now();
    std::size_t hits = 0;
    for (const auto& p : pings) hits += idx.isNearPort(p.lat, p.lon, 10000.0);
    return {std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), hits};
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <ais.csv> [ports.csv] [max_pings]\n", argv[0]);
        return 2;
    }
    const std::string portsPath = argc > 2 ? argv[2] : "data/port_dataset.csv";
    const std::size_t maxPings = argc > 3 ? std::strtoull(argv[3], nullptr, 10) : 1000000;

    SpatialIndex grid;
    PortLoader::loadPortsFromCSV(portsPath, grid);
    LinearIndex linear;
    {
        std::FILE* f = std::fopen(portsPath.c_str(), "r");
        char line[512];
        std::fgets(line, sizeof line, f);
        while (std::fgets(line, sizeof line, f)) {
            std::string s(line);
            std::size_t c3 = 0;
            for (int i = 0; i < 3; ++i) c3 = s.find(',', c3) + 1;
            const std::size_t c4 = s.find(',', c3);
            linear.ports.emplace_back(std::atof(s.substr(c3, c4 - c3).c_str()), std::atof(s.substr(c4 + 1).c_str()));
        }
        std::fclose(f);
    }

    std::vector<PositionUpdate> pings;
    CSVDataSource source(argv[1]);
    try {
        source.start([&](const PositionUpdate& u) {
            if (pings.size() >= maxPings) throw 0;
            pings.push_back(u);
        });
    } catch (int) {
    }

    const auto [gridSecs, gridHits] = run(grid, pings);
    const auto [linSecs, linHits] = run(linear, pings);
    std::printf("%zu ports, %zu ping lookups (10 km radius)\n", grid.size(), pings.size());
    std::printf("linear scan : %8.3fs  %8.0f ns/lookup  (%zu near port)\n", linSecs, linSecs * 1e9 / pings.size(), linHits);
    std::printf("grid index  : %8.3fs  %8.0f ns/lookup  (%zu near port)\n", gridSecs, gridSecs * 1e9 / pings.size(), gridHits);
    std::printf("speedup     : %.0fx\n", linSecs / gridSecs);
    return linHits == gridHits ? 0 : 1;
}
