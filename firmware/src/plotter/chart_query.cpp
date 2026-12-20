#include "chart_data.h"
#include <math.h>

namespace mui {

static inline float ula(double lat) { return (float)((lat - CH_LAT0) / CH_LATS * 65535.0); }
static inline float ulo(double lon) { return (float)((lon - CH_LON0) / CH_LONS * 65535.0); }
constexpr float MLA = CH_LATS * 110570.0f / 65535.0f;
static inline float mlo(double lat) { return (float)(CH_LONS * 111320.0 / 65535.0 * cos(lat * 0.0174532925)); }

bool chartCovers(double lat, double lon) { return lat > CH_LAT0 && lat < CH_LAT1 && lon > CH_WEST && lon < CH_LON1; }

// How many times the shape crosses the parallel `la` west of `lo`, modulo 2.
static bool westParity(const ChartShape& s, float la, float lo) {
  bool in = false;
  // Depth lines start at the north or west edge. From a west-edge start the line continues up that edge.
  if (s.shelf) { const uint16_t* f = kChartPts + 2 * kChartChunks[s.chunk].first; in = la > f[0] && lo > f[1]; }
  for (int c = s.chunk; c < s.chunk + s.count; c++) {
    const ChartChunk& k = kChartChunks[c];
    if (k.la1 < la || k.la0 > la || k.lo0 > lo) continue;
    const uint16_t* p = kChartPts + 2 * k.first;
    for (int i = 1; i < k.n; i++) {
      const float a0 = p[2 * i - 2], a1 = p[2 * i];
      if ((a0 > la) == (a1 > la)) continue;
      const float o0 = p[2 * i - 1], o1 = p[2 * i + 1];
      if (o0 + (la - a0) * (o1 - o0) / (a1 - a0) < lo) in = !in;
    }
  }
  return in;
}
bool chartIsLand(double lat, double lon) {
  const float la = ula(lat), lo = ulo(lon);
  bool in = false;
  for (int i = 0; i < kLandShapes; i++) in ^= westParity(kChartShapes[i], la, lo);
  return in;
}
bool chartDepthBand(double lat, double lon, int& lo, int& hi) {
  if (!chartCovers(lat, lon) || chartIsLand(lat, lon)) return false;
  lo = 0; hi = 0;
  // shelf lines run deepest first; being east of one means shallower than it
  for (int i = kLandShapes; i < kChartShapeCount; i++) {
    const ChartShape& s = kChartShapes[i];
    if (!s.shelf) continue;
    if (westParity(s, ula(lat), ulo(lon))) hi = s.depth;
    else { lo = s.depth; return true; }
  }
  return true;
}
float chartLandHit(GeoPt a, GeoPt b) {
  const float ay = ula(a.lat), ax = ulo(a.lon), by = ula(b.lat), bx = ulo(b.lon);
  const float y0 = fminf(ay, by), y1 = fmaxf(ay, by), x0 = fminf(ax, bx), x1 = fmaxf(ax, bx);
  const float ry = by - ay, rx = bx - ax;
  float best = 2;
  for (int i = 0; i < kLandShapes; i++) for (int c = kChartShapes[i].chunk; c < kChartShapes[i].chunk + kChartShapes[i].count; c++) {
    const ChartChunk& k = kChartChunks[c];
    if (k.la0 > y1 || k.la1 < y0 || k.lo0 > x1 || k.lo1 < x0) continue;
    const uint16_t* p = kChartPts + 2 * k.first;
    for (int j = 1; j < k.n; j++) {
      const float py = p[2 * j - 2], px = p[2 * j - 1], sy = p[2 * j] - py, sx = p[2 * j + 1] - px;
      const float den = rx * sy - ry * sx;
      if (den == 0) continue;
      const float qx = px - ax, qy = py - ay, t = (qx * sy - qy * sx) / den, u = (qx * ry - qy * rx) / den;
      if (t >= 0 && t <= 1 && u >= 0 && u <= 1 && t < best) best = t;
    }
  }
  if (best > 1) return -1;
  const float dy = ry * MLA, dx = rx * mlo(a.lat);
  return best * sqrtf(dx * dx + dy * dy);
}
int chartRocksNear(GeoPt a, GeoPt b, float off, float& first) {
  const float kx = mlo(a.lat), ay = ula(a.lat), ax = ulo(a.lon);
  const float ry = (ula(b.lat) - ay) * MLA, rx = (ulo(b.lon) - ax) * kx, L = sqrtf(rx * rx + ry * ry);
  int n = 0;
  first = -1;
  if (L < 1) return 0;
  for (int i = 0; i < kChartMarkCount; i++) {
    if (kChartMarks[i].kind != 0) continue;
    const float qy = (kChartMarks[i].la - ay) * MLA, qx = (kChartMarks[i].lo - ax) * kx;
    const float al = (qx * rx + qy * ry) / L, ac = fabsf(qx * ry - qy * rx) / L;
    if (al < 0 || al > L || ac > off) continue;
    n++;
    if (first < 0 || al < first) first = al;
  }
  return n;
}

}  // namespace mui
