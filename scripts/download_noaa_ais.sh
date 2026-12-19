#!/usr/bin/env bash
# Downloads one day of US coastal AIS data from NOAA's MarineCadastre archive.
#   usage: scripts/download_noaa_ais.sh 2024-12-29
# Produces data/AIS_YYYY_MM_DD.csv (~700 MB uncompressed, ~7M position reports).
set -euo pipefail

date="${1:-2024-12-29}"
IFS=- read -r year month day <<<"$date"
name="AIS_${year}_${month}_${day}"
url="https://coast.noaa.gov/htdata/CMSP/AISDataHandler/${year}/${name}.zip"

mkdir -p data
if [[ -f "data/${name}.csv" ]]; then
  echo "data/${name}.csv already exists"
  exit 0
fi
echo "Downloading ${url}"
curl -fL --progress-bar -o "data/${name}.zip" "$url"
unzip -o -q "data/${name}.zip" -d data
rm "data/${name}.zip"
echo "Wrote data/${name}.csv"
