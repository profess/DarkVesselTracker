#ifndef EVENTWRITER_H
#define EVENTWRITER_H

#include "../IngestionLayer/DarkEvent.h"

#include <ostream>
#include <string>

enum class OutputFormat { Jsonl, Csv };

// Serializes DarkEvents as JSON Lines or CSV.
class EventWriter {
public:
    EventWriter(std::ostream& out, OutputFormat format) : out_(out), format_(format) {}

    void writeHeader() {
        if (format_ == OutputFormat::Csv) {
            out_ << "event_id,mmsi,phase,start_time,end_time,gap_seconds,start_lat,start_lon,"
                    "end_lat,end_lon,speed_before_loss,speed_after_reappearance,distance_km,"
                    "implied_speed_knots,confidence,risk_score,near_port\n";
        }
    }

    void write(const DarkEvent& e) {
        if (format_ == OutputFormat::Csv) {
            out_ << e.event_id << ',' << e.mmsi << ',' << toString(e.phase) << ',' << e.start_time << ','
                 << e.end_time << ',' << e.gap_seconds << ',' << e.start_lat << ',' << e.start_lon << ','
                 << e.end_lat << ',' << e.end_lon << ',' << e.speed_before_loss << ','
                 << e.speed_after_reappearance << ',' << e.distance_km << ',' << e.implied_speed_knots << ','
                 << e.confidence << ',' << e.risk_score << ',' << (e.near_port ? 1 : 0) << '\n';
        } else {
            out_ << "{\"event_id\":" << e.event_id << ",\"mmsi\":" << e.mmsi << ",\"phase\":\""
                 << toString(e.phase) << "\",\"start_time\":" << e.start_time << ",\"end_time\":"
                 << e.end_time << ",\"gap_seconds\":" << e.gap_seconds << ",\"start_lat\":" << e.start_lat
                 << ",\"start_lon\":" << e.start_lon << ",\"end_lat\":" << e.end_lat << ",\"end_lon\":"
                 << e.end_lon << ",\"speed_before_loss\":" << e.speed_before_loss
                 << ",\"speed_after_reappearance\":" << e.speed_after_reappearance << ",\"distance_km\":"
                 << e.distance_km << ",\"implied_speed_knots\":" << e.implied_speed_knots
                 << ",\"confidence\":" << e.confidence << ",\"risk_score\":" << e.risk_score
                 << ",\"near_port\":" << (e.near_port ? "true" : "false") << "}\n";
        }
    }

private:
    std::ostream& out_;
    OutputFormat format_;
};

#endif  // EVENTWRITER_H
