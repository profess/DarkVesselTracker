#ifndef PORTLOADER_H
#define PORTLOADER_H

#include "../IngestionLayer/SpatialIndex.h"
#include "Port.h"

#include <cstddef>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace PortLoader {
// Loads a World Port Index extract (index, region, name, lat, lon) into the spatial index.
// Returns the number of ports loaded; rows with unparseable coordinates are skipped.
inline std::size_t loadPortsFromCSV(const std::string& filepath, SpatialIndex& index) {
    std::ifstream file(filepath);
    if (!file.is_open()) {
        throw std::runtime_error("Failed to open ports file: " + filepath);
    }

    std::string line;
    std::getline(file, line);  // header

    std::size_t loaded = 0;
    while (std::getline(file, line)) {
        std::stringstream ss(line);
        const Port port = loadPort(ss);
        try {
            const double lat = std::stod(port.lat_str);
            const double lon = std::stod(port.lon_str);
            if (lat < -90 || lat > 90 || lon < -180 || lon > 180) continue;
            index.addPort(lat, lon);
            ++loaded;
        } catch (const std::exception&) {
            // malformed row
        }
    }
    return loaded;
}
}  // namespace PortLoader

#endif  // PORTLOADER_H
