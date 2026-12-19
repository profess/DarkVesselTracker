# DarkVesselTracker

[![CI](https://github.com/profess/DarkVesselTracker/actions/workflows/ci.yml/badge.svg)](https://github.com/profess/DarkVesselTracker/actions/workflows/ci.yml)

A C++20 engine that replays AIS (Automatic Identification System) ship-position feeds and
flags vessels that **go dark**, meaning they stop transmitting while at sea. Ships switch off AIS to hide
illegal fishing, sanctions evasion, and ship-to-ship transfers, so long gaps away from port
are worth a closer look.

It processes a full day of NOAA US coastal AIS data (**6.9M position reports, 15.7k
vessels**) in **under 4 seconds** on a laptop and emits each dark period as a structured event
with where the ship went silent, where it reappeared, how far it moved, and the speed that
movement implies.

```
$ ./build/vessel_detect data/AIS_2024_12_29.csv --out events.jsonl

--- DarkVesselTracker summary ---
ports indexed        3825
rows read            6889666 (15465 malformed)
pings accepted       6873147 (1054 invalid, 0 too late to reorder)
vessels tracked      15744
dark events          1863 started, 1232 ended, 631 still dark at end of feed
elapsed              3.85s (1.79M rows/s)  [parse 3.10s, sort 0.44s, track 0.31s]

longest closed gaps:
  MMSI 538001859  dark 20h 20m  moved    38.4 km  (18.1959, -64.6078) -> (18.1725, -64.2456)
  MMSI 563208800  dark 20h 18m  moved   486.9 km  (26.6190, -95.1910) -> (22.4422, -96.6377)
  MMSI 256785000  dark 19h 54m  moved    29.1 km  (34.9623, -125.3513) -> (34.9224, -125.0352)
  ...
```

## How it works

```mermaid
flowchart LR
    A[AIS CSV] --> B[CSVDataSource<br/>header-mapped parser]
    B --> C[Sort by event time<br/>or reorder buffer]
    C --> D[IngestionLayer<br/>validation]
    D --> E[VesselTracker<br/>per-MMSI state]
    P[World Port Index] --> S[SpatialIndex<br/>1° grid]
    S -. near port? .-> E
    E -->|DarkEvent| Q[ConcurrentQueue]
    Q --> W[Writer thread<br/>JSONL / CSV]
```

* **Parsing.** `CSVDataSource` finds the columns it needs by header name, parses numbers
  with `from_chars`/`strtod` and timestamps with a hand-written ISO-8601 parser
  (`std::get_time` + `timegm` cost more than the rest of the row combined), and skips
  malformed rows instead of throwing.
* **Event-time ordering.** Archived NOAA files are *not* time-ordered: whole batches of
  pings from hours earlier appear late in the file. By default the file is loaded and
  `stable_sort`ed by timestamp before replay. For live or nearly ordered feeds, `--stream`
  feeds rows straight in through a **watermark reorder buffer** (a min-heap that holds
  pings for a configurable window and releases them in timestamp order).
* **Detection.** `VesselTracker` keeps the last known state per MMSI and finds dark periods two ways:
  * **Gap detection.** A ping that arrives more than the threshold (default 60 min) after the
    vessel's previous one emits a `started` + `ended` pair.
  * **Silence detection.** A sweep that runs every 5 minutes of *event* time opens a `started` event
    for vessels that have gone quiet. Their next ping emits the matching `ended`, and
    vessels still silent when the feed ends are reported too.

  Gaps that begin or end within 10 km of a port, or where the vessel wasn't underway
  (≥ 2 kn), are ignored. All timing comes from the data, never the wall clock, so a replay gives
  byte-identical output however fast it runs.
* **Port lookups.** `SpatialIndex` buckets 3,824 World Port Index ports into a 1°×1°
  grid. A radius query visits only the cells its bounding box overlaps, wraps across the
  antimeridian, and widens near the poles. It is checked against brute force on random
  points in the tests.
* **Output.** Events go through a mutex/condition-variable `ConcurrentQueue` to a
  consumer thread that writes JSON Lines or CSV while the main thread keeps tracking.
  `close()` gives the consumer a clean drain-then-exit shutdown.

### Event fields

| field | meaning |
|---|---|
| `phase` | `started` (vessel went silent) or `ended` (vessel reappeared) |
| `start_time`, `end_time`, `gap_seconds` | last ping before the gap, and the detection or reappearance time (epoch s) |
| `start_lat/lon`, `end_lat/lon` | where it went dark and where it came back |
| `distance_km`, `implied_speed_knots` | great-circle distance covered while dark and the average speed that requires. Values far above the vessel's normal speed suggest position spoofing or identity reuse |
| `speed_before_loss`, `speed_after_reappearance` | reported speed over ground (knots) |
| `confidence`, `risk_score` | heuristic 0-1 scores from gap length, speed, and port proximity |
| `near_port` | whether the reappearance was within the port radius |

## Performance

Apple M1 Pro, Release build, NOAA AIS for 2024-12-29 (760 MB CSV, 6.89M rows):

| stage | time |
|---|---|
| parse CSV | 3.1 s |
| sort by timestamp | 0.44 s |
| track + detect (6.87M pings) | 0.31 s (~22M pings/s) |
| **total** | **3.9 s**, 0.6-0.7 GB peak RSS |

Port lookup, grid index against the original linear scan over every port (500k real pings, 10 km radius,
`port_lookup_bench`):

| | per lookup | total |
|---|---|---|
| linear scan | 96.9 µs | 48.4 s |
| 1° grid | 0.15 µs | 0.08 s |
| | **632× faster** | identical results |

Port lookups also happen only when a gap crosses the threshold, not on every ping.

## Build and run

Requires CMake ≥ 3.20 and a C++20 compiler (GCC 11+, Clang 14+, MSVC 19.30+). GoogleTest
is fetched automatically.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

# 5k-row slice of real NOAA data that ships with the repo
./build/vessel_detect data/sample_ais.csv --format csv

# a full day of data (~276 MB download)
scripts/download_noaa_ais.sh 2024-12-29
./build/vessel_detect data/AIS_2024_12_29.csv --out events.jsonl

# benchmark the spatial index
cmake --build build --target port_lookup_bench
./build/port_lookup_bench data/AIS_2024_12_29.csv
```

```
Usage: vessel_detect <ais.csv> [options]
  --ports <file>          Port list CSV (default: data/port_dataset.csv)
  --threshold-min <n>     Silence (minutes) before a vessel counts as dark (default: 60)
  --port-radius-km <n>    Ignore gaps within this distance of a port (default: 10)
  --min-speed <knots>     Only flag vessels that were underway (default: 2)
  --out <file>            Write events here instead of stdout
  --format <jsonl|csv>    Event output format (default: jsonl)
  --stream                Feed rows in file order through the reorder buffer
  --reorder-min <n>       Reorder-buffer window in --stream mode (default: 30)
  --quiet                 Do not print the run summary
```

## Testing

27 GoogleTest cases cover the parser (malformed rows, CRLF, reordered columns), the
timestamp parser, the spatial index (cell boundaries, antimeridian, poles, a 2,000-query
brute-force comparison), the concurrent queue (multi-producer, close/drain), the tracker
(gap and silence detection, port and speed filters, out-of-order input, jittered feeds
through the reorder buffer), and an end-to-end run on the real-data sample. CI builds on
Linux and macOS in Debug and Release and runs the suite under ASan/UBSan and TSan.

## Project layout

```
DataSource/      AIS CSV parsing, timestamp parsing, PositionUpdate
IngestionLayer/  VesselTracker, SpatialIndex, ConcurrentQueue, validation
PortLoading/     World Port Index loader
Output/          JSONL / CSV event writer
Test/            GoogleTest suite
bench/           spatial index benchmark
scripts/         NOAA download + port-list helper
data/            port list and a small real AIS sample
```

## Limitations and next steps

* The NOAA feed comes from **terrestrial** receivers, so many gaps are ships sailing out of coverage
  rather than switching AIS off. A production system would add satellite AIS
  and a receiver-coverage model.
* Sorting needs the whole file in memory (~0.7 GB for one day). Multi-day runs would use an
  external merge sort or per-day partitions.
* `confidence` and `risk_score` are hand-tuned heuristics, not a trained model.

## Data

AIS data: [NOAA Office for Coastal Management / MarineCadastre.gov](https://hub.marinecadastre.gov/pages/vesseltraffic)
(public domain). Port locations: NGA World Port Index.
