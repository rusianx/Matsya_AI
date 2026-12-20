#pragma once
// Read-only chart: coast, depth lines, marks, spot depths. See tools/generate_assets.py for sources.
// Position units: latitude 15.4..20.4 N and longitude 70.9..74.9 E, each scaled to 0..65535.
#include <stdint.h>

namespace mui {

constexpr float CH_LAT0 = 15.4f, CH_LON0 = 70.9f, CH_LATS = 5.0f, CH_LONS = 4.0f;
constexpr float CH_LAT1 = 20.4f, CH_LON1 = 74.8f, CH_WEST = 71.003f;  // charted area inside that frame

struct ChartChunk { uint16_t first; uint8_t n; uint16_t la0, la1, lo0, lo1; };
struct ChartShape { uint16_t chunk, count; uint16_t depth; uint8_t shelf; };  // depth 0 = land
struct ChartMark { uint8_t kind; uint16_t la, lo; };                          // 0 rock/wreck, 1 buoy/beacon, 2 light
struct Sounding { uint16_t la, lo, m; uint8_t level; };

extern const uint16_t kChartPts[];
extern const ChartChunk kChartChunks[];
extern const ChartShape kChartShapes[];
extern const ChartMark kChartMarks[];
extern const Sounding kSoundings[];
extern const int kLandShapes, kChartShapeCount, kChartMarkCount, kSoundingCount;

struct GeoPt { double lat, lon; };

// Questions about the chart (all from the packed data; GEBCO depth is approximate).
bool chartCovers(double lat, double lon);
bool chartIsLand(double lat, double lon);
// Depth band from the GEBCO contours, e.g. 10..20. hi = 0 means deeper than lo. False on land or off the chart.
bool chartDepthBand(double lat, double lon, int& lo, int& hi);
// Metres from a to the first coast crossing on the straight line a-b, or -1.
float chartLandHit(GeoPt a, GeoPt b);
// Charted rocks within `offM` of the line. Returns the count; first = metres along the line to the nearest.
int chartRocksNear(GeoPt a, GeoPt b, float offM, float& first);

}  // namespace mui
