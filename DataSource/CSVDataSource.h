#ifndef CSVDATASOURCE_H
#define CSVDATASOURCE_H

#include "IDataSource.h"

#include <cstdint>
#include <string>

// Streams PositionUpdates out of a NOAA / MarineCadastre AIS CSV file.
// Columns are located by header name (MMSI, BaseDateTime, LAT, LON, SOG), so
// column order and extra columns do not matter. Malformed rows are counted and skipped.
class CSVDataSource : public IDataSource {
public:
    explicit CSVDataSource(std::string filepath);

    void start(UpdateCallback callback) override;

    [[nodiscard]] std::uint64_t rowsRead() const { return rows_read_; }
    [[nodiscard]] std::uint64_t rowsSkipped() const { return rows_skipped_; }

private:
    std::string filepath_;
    std::uint64_t rows_read_ = 0;
    std::uint64_t rows_skipped_ = 0;
};

#endif  // CSVDATASOURCE_H
