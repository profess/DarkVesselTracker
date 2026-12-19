#include "DataSource/CSVDataSource.h"
#include "IngestionLayer/VesselTracker.h"
#include "Output/EventWriter.h"
#include "PortLoading/PortLoader.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace {

struct Options {
    std::string aisPath;
    std::string portsPath = "data/port_dataset.csv";
    std::string outPath;  // empty = stdout
    OutputFormat format = OutputFormat::Jsonl;
    DetectionConfig detection;
    bool quiet = false;
    bool stream = false;
};

void usage(const char* prog) {
    std::cerr <<
        "Usage: " << prog << " <ais.csv> [options]\n\n"
        "Replays an AIS position feed and reports vessels that go dark (stop transmitting)\n"
        "away from port.\n\n"
        "Options:\n"
        "  --ports <file>          Port list CSV (default: data/port_dataset.csv)\n"
        "  --threshold-min <n>     Silence (minutes) before a vessel counts as dark (default: 60)\n"
        "  --port-radius-km <n>    Ignore gaps within this distance of a port (default: 10)\n"
        "  --min-speed <knots>     Only flag vessels that were underway (default: 2)\n"
        "  --stream                Feed rows straight into the tracker in file order, relying on\n"
        "                          the reorder buffer (for live / nearly time-ordered feeds).\n"
        "                          Default: load the file and sort it by timestamp first.\n"
        "  --reorder-min <n>       Reorder-buffer window in --stream mode (default: 30)\n"
        "  --out <file>            Write events here instead of stdout\n"
        "  --format <jsonl|csv>    Event output format (default: jsonl)\n"
        "  --quiet                 Do not print the run summary\n";
}

bool parseArgs(int argc, char** argv, Options& o) {
    o.detection.darkThresholdSeconds = 3600;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) throw std::invalid_argument("missing value for " + a);
            return argv[++i];
        };
        if (a == "-h" || a == "--help") return false;
        if (a == "--ports") o.portsPath = next();
        else if (a == "--threshold-min") o.detection.darkThresholdSeconds = std::stoull(next()) * 60;
        else if (a == "--port-radius-km") o.detection.nearPortRadiusMeters = std::stod(next()) * 1000.0;
        else if (a == "--reorder-min") o.detection.reorderWindowSeconds = std::stoull(next()) * 60;
        else if (a == "--min-speed") o.detection.minimumOpenWaterSpeedKnots = std::stod(next());
        else if (a == "--out") o.outPath = next();
        else if (a == "--format") {
            const std::string f = next();
            if (f == "csv") o.format = OutputFormat::Csv;
            else if (f == "jsonl") o.format = OutputFormat::Jsonl;
            else throw std::invalid_argument("unknown format: " + f);
        } else if (a == "--quiet") o.quiet = true;
        else if (a == "--stream") o.stream = true;
        else if (!a.empty() && a[0] == '-') throw std::invalid_argument("unknown option: " + a);
        else if (o.aisPath.empty()) o.aisPath = a;
        else throw std::invalid_argument("unexpected argument: " + a);
    }
    return !o.aisPath.empty();
}

std::string formatDuration(std::uint64_t seconds) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lluh %02llum",
                  static_cast<unsigned long long>(seconds / 3600),
                  static_cast<unsigned long long>((seconds % 3600) / 60));
    return buf;
}

}  // namespace

int main(int argc, char** argv) {
    Options opt;
    try {
        if (!parseArgs(argc, argv, opt)) {
            usage(argv[0]);
            return 2;
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n\n";
        usage(argv[0]);
        return 2;
    }

    try {
        SpatialIndex ports;
        const std::size_t portCount = PortLoader::loadPortsFromCSV(opt.portsPath, ports);

        std::ofstream file;
        std::ostream* out = &std::cout;
        if (!opt.outPath.empty()) {
            file.open(opt.outPath);
            if (!file) throw std::runtime_error("cannot open output file: " + opt.outPath);
            out = &file;
        }
        EventWriter writer(*out, opt.format);
        writer.writeHeader();

        if (!opt.stream) opt.detection.reorderWindowSeconds = 0;  // input is sorted below
        VesselTracker tracker(std::move(ports), opt.detection);
        std::vector<DarkEvent> closed;

        // Consumer thread: drains the event queue and writes events while the main thread
        // keeps parsing and tracking.
        std::thread consumer([&] {
            tracker.eventProcessor([&](const DarkEvent& e) {
                writer.write(e);
                if (e.phase == DarkEventPhase::Ended) closed.push_back(e);
            });
        });

        using Clock = std::chrono::steady_clock;
        auto seconds = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double>(b - a).count(); };
        const auto t0 = Clock::now();
        double parseSecs = 0, sortSecs = 0;
        CSVDataSource source(opt.aisPath);
        try {
            if (opt.stream) {
                source.start([&](const PositionUpdate& u) { tracker.updateVessel(u); });
            } else {
                // Archived AIS dumps are not in time order (whole batches of earlier pings show
                // up hours later in the file), so sort by event time and then replay.
                std::vector<PositionUpdate> pings;
                pings.reserve(1 << 20);
                source.start([&](const PositionUpdate& u) { pings.push_back(u); });
                const auto t1 = Clock::now();
                std::stable_sort(pings.begin(), pings.end(), [](const PositionUpdate& a, const PositionUpdate& b) {
                    return a.timestamp < b.timestamp;
                });
                const auto t2 = Clock::now();
                parseSecs = seconds(t0, t1);
                sortSecs = seconds(t1, t2);
                for (const auto& u : pings) tracker.updateVessel(u);
            }
        } catch (...) {
            tracker.finish();
            consumer.join();
            throw;
        }
        tracker.finish();
        consumer.join();
        out->flush();
        const double secs = seconds(t0, Clock::now());

        if (!opt.quiet) {
            const TrackerStats s = tracker.stats();
            std::fprintf(stderr,
                "\n--- DarkVesselTracker summary ---\n"
                "ports indexed        %zu\n"
                "rows read            %llu (%llu malformed)\n"
                "pings accepted       %llu (%llu invalid, %llu too late to reorder)\n"
                "vessels tracked      %llu\n"
                "dark events          %llu started, %llu ended, %llu still dark at end of feed\n"
                "elapsed              %.2fs (%.2fM rows/s)",
                portCount,
                static_cast<unsigned long long>(source.rowsRead()),
                static_cast<unsigned long long>(source.rowsSkipped()),
                static_cast<unsigned long long>(s.accepted), static_cast<unsigned long long>(s.rejected),
                static_cast<unsigned long long>(s.late),
                static_cast<unsigned long long>(s.vessels),
                static_cast<unsigned long long>(s.eventsStarted), static_cast<unsigned long long>(s.eventsEnded),
                static_cast<unsigned long long>(s.stillDark),
                secs, secs > 0 ? static_cast<double>(source.rowsRead()) / secs / 1e6 : 0.0);
            if (!opt.stream) {
                std::fprintf(stderr, "  [parse %.2fs, sort %.2fs, track %.2fs]", parseSecs, sortSecs,
                             secs - parseSecs - sortSecs);
            }
            std::fprintf(stderr, "\n");

            std::sort(closed.begin(), closed.end(),
                      [](const DarkEvent& a, const DarkEvent& b) { return a.gap_seconds > b.gap_seconds; });
            if (!closed.empty()) {
                std::fprintf(stderr, "\nlongest closed gaps:\n");
                for (std::size_t i = 0; i < std::min<std::size_t>(5, closed.size()); ++i) {
                    const DarkEvent& e = closed[i];
                    std::fprintf(stderr, "  MMSI %-10u dark %-8s moved %7.1f km  (%.4f, %.4f) -> (%.4f, %.4f)\n",
                                 e.mmsi, formatDuration(e.gap_seconds).c_str(), e.distance_km,
                                 e.start_lat, e.start_lon, e.end_lat, e.end_lon);
                }
            }
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
