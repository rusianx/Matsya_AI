#include "limits.h"
#include <math.h>
#include <new>
#include <string.h>
#include "weather.h"  // crc32

namespace mui {

extern const uint32_t kLimitsWords[];
extern const uint32_t kLimitsBytes;
Limits gLimits;

static_assert(sizeof(LimitHead) == 48 && sizeof(LimitArea) == 104, "must match tools/build_limits.py");

float limitBuffer(uint8_t k) {
  return k == LK_INTL ? MATSYA_LIMIT_INTL_M : k == LK_EEZ ? MATSYA_LIMIT_EEZ_M : isZone(k) ? MATSYA_LIMIT_ZONE_M : 0;
}

// ---------------------------------------------------------------- data
Limits::Limits() { useBuiltIn(); }
Limits::~Limits() { delete[] own_; }
void Limits::point(const uint8_t* p) {
  h_ = reinterpret_cast<const LimitHead*>(p);
  a_ = reinterpret_cast<const LimitArea*>(p + sizeof(LimitHead));
  p_ = reinterpret_cast<const LimitPt*>(p + sizeof(LimitHead) + h_->areas * sizeof(LimitArea));
}
void Limits::useBuiltIn() {
  delete[] own_; own_ = nullptr;
  point(reinterpret_cast<const uint8_t*>(kLimitsWords));
}
void Limits::clear() { delete[] own_; own_ = nullptr; h_ = nullptr; }
bool Limits::check(const uint8_t* p, size_t n) {
  LimitHead h;
  if (n < sizeof h + 4 || n > LIMITS_MAX_BYTES) return false;
  memcpy(&h, p, sizeof h);
  if (memcmp(h.magic, "MLM1", 4) || h.version != 1 || h.size != sizeof h || !h.areas || h.areas > LIMITS_MAX || h.points > LIMIT_PTS_MAX) return false;
  if (n != sizeof h + h.areas * sizeof(LimitArea) + h.points * sizeof(LimitPt) + 4) return false;
  uint32_t crc;
  memcpy(&crc, p + n - 4, 4);
  if (crc32(p, n - 4) != crc) return false;
  if (h.win[0] >= h.win[1] || h.win[2] >= h.win[3] || h.zones[0] >= h.zones[1] || h.zones[2] >= h.zones[3]) return false;
  for (int i = 0; i < h.areas; i++) {
    LimitArea a;
    memcpy(&a, p + sizeof h + i * sizeof a, sizeof a);
    if (a.kind >= LK_COUNT || a.rule >= LR_COUNT || a.n < 3 || a.real < 2 || a.real > a.n || a.first + a.n > h.points || (a.ring != 0) != (a.real == a.n)) return false;
    if (!memchr(a.name, 0, sizeof a.name) || !memchr(a.src, 0, sizeof a.src) || !a.name[0] || !a.src[0]) return false;
    for (int k = 0; k < a.n; k++) {
      LimitPt q;
      memcpy(&q, p + sizeof h + h.areas * sizeof a + (a.first + k) * sizeof q, sizeof q);
      if (q.la < a.la0 || q.la > a.la1 || q.lo < a.lo0 || q.lo > a.lo1 || q.la < -90000000 || q.la > 90000000 || q.lo < -180000000 || q.lo > 180000000) return false;
    }
  }
  return true;
}
bool Limits::load(const uint8_t* p, size_t n) {
  if (!p || !check(p, n)) return false;
  uint8_t* b = new (std::nothrow) uint8_t[n];
  if (!b) return false;
  memcpy(b, p, n);
  delete[] own_;
  own_ = b;
  point(b);
  return true;
}
bool Limits::loadNewer(const uint8_t* p, size_t n) {
  LimitHead h;
  if (!p || !check(p, n)) return false;
  memcpy(&h, p, sizeof h);
  return h.retrieved > retrieved() && load(p, n);
}
bool Limits::inBox(const int32_t* b, double lat, double lon) {
  return b && lat * 1e6 >= b[0] && lat * 1e6 <= b[1] && lon * 1e6 >= b[2] && lon * 1e6 <= b[3];
}

// ---------------------------------------------------------------- geometry
// Everything is worked out in metres around the boat, so plain floats are exact enough close by, where it matters.
static inline int32_t micro(double v) { return (int32_t)lround(v * 1e6); }
constexpr float M_LAT = 0.11057f;  // metres per millionth of a degree
static inline float mLon(double lat) { return 0.11132f * cosf((float)lat * 0.01745329f); }

bool Limits::inside(int i, double lat, double lon) const {
  const LimitArea& a = a_[i];
  const int32_t la = micro(lat), lo = micro(lon);
  if (la < a.la0 || la > a.la1 || lo < a.lo0 || lo > a.lo1) return false;
  const LimitPt* p = pts(i);
  bool in = false;
  for (int k = 0, j = a.n - 1; k < a.n; j = k++) {
    if ((p[k].la > la) == (p[j].la > la)) continue;  // most points end here
    if ((float)(lo - p[k].lo) < (float)(p[j].lo - p[k].lo) * (float)(la - p[k].la) / (float)(p[j].la - p[k].la)) in = !in;
  }
  return in;
}
float Limits::distance(int i, double lat, double lon) const {
  const LimitArea& a = a_[i];
  const LimitPt* p = pts(i);
  const int32_t la = micro(lat), lo = micro(lon);
  const float kx = mLon(lat);
  const int segs = a.ring ? a.n : a.real - 1;
  float best = 1e18f;
  float x0 = (p[0].lo - lo) * kx, y0 = (p[0].la - la) * M_LAT;
  for (int k = 1; k <= segs; k++) {
    const LimitPt& q = p[k == a.n ? 0 : k];
    const float x1 = (q.lo - lo) * kx, y1 = (q.la - la) * M_LAT, dx = x1 - x0, dy = y1 - y0, L = dx * dx + dy * dy;
    float t = L > 0 ? -(x0 * dx + y0 * dy) / L : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float ex = x0 + t * dx, ey = y0 + t * dy, d = ex * ex + ey * ey;
    if (d < best) best = d;
    x0 = x1; y0 = y1;
  }
  return sqrtf(best);
}
float Limits::crossing(int i, GeoPt a, GeoPt b) const {
  const LimitArea& r = a_[i];
  const LimitPt* p = pts(i);
  const int32_t la = micro(a.lat), lo = micro(a.lon), la2 = micro(b.lat), lo2 = micro(b.lon);
  if ((la < r.la0 && la2 < r.la0) || (la > r.la1 && la2 > r.la1) || (lo < r.lo0 && lo2 < r.lo0) || (lo > r.lo1 && lo2 > r.lo1)) return -1;
  const float kx = mLon(a.lat), rx = (lo2 - lo) * kx, ry = (la2 - la) * M_LAT;
  const int segs = r.ring ? r.n : r.real - 1;
  float best = 2;
  float x0 = (p[0].lo - lo) * kx, y0 = (p[0].la - la) * M_LAT;
  for (int k = 1; k <= segs; k++) {
    const LimitPt& q = p[k == r.n ? 0 : k];
    const float x1 = (q.lo - lo) * kx, y1 = (q.la - la) * M_LAT, sx = x1 - x0, sy = y1 - y0, den = rx * sy - ry * sx;
    if (den != 0) {
      const float t = (x0 * sy - y0 * sx) / den, u = (x0 * ry - y0 * rx) / den;
      if (t >= 0 && t <= 1 && u >= 0 && u <= 1 && t < best) best = t;
    }
    x0 = x1; y0 = y1;
  }
  return best > 1 ? -1 : best * sqrtf(rx * rx + ry * ry);
}
int Limits::onRoute(GeoPt a, GeoPt b, float& at) const {
  int hit = -1;
  for (int i = 0; i < count(); i++) {
    if (!isRouteLimit(area(i).kind)) continue;
    float m = bad(i, a.lat, a.lon) ? 0 : crossing(i, a, b);
    if (m < 0 || (hit >= 0 && area(i).kind >= area(hit).kind)) continue;  // the strictest, not the first
    hit = i; at = m;
  }
  return hit;
}
int Limits::zoneAt(double lat, double lon) const {
  int hit = -1;
  for (int i = 0; i < count(); i++) if (isZone(area(i).kind) && (hit < 0 || area(i).kind < area(hit).kind) && inside(i, lat, lon)) hit = i;
  return hit;
}

// ---------------------------------------------------------------- watching
bool fixReliable(const GpsFix& g, float maxHdop) {
  return g.valid && g.ageMs < 3000 && !g.positionJump && g.satellites >= 4 && g.hdop > 0 && g.hdop <= maxHdop;
}
void LimitWatch::reset() {
  for (State& s : s_) s = State();
  any_ = unsure_ = uncovered_ = false;
  lastFix_ = 0;
}
void LimitWatch::note(const LimitArea& a, LimitWhat w, const GpsFix& g, uint32_t epoch) {
  memmove(log_.e + 1, log_.e, (LIMIT_LOG - 1) * sizeof log_.e[0]);
  LimitEvent& e = log_.e[0];
  memset((void*)&e, 0, sizeof e);
  e.epoch = epoch; e.lat = (float)g.latitude; e.lon = (float)g.longitude; e.kind = a.kind; e.what = w;
  strncpy(e.name, a.name, sizeof e.name - 1);
  if (log_.n < (uint32_t)LIMIT_LOG) log_.n++;
}
bool LimitWatch::update(const Limits& l, const GpsFix& g, float maxHdop, uint32_t epoch, uint32_t ms) {
  const bool good = fixReliable(g, maxHdop);
  if (good) goodMs_ = ms;
  // A weak or lost position says nothing about sides. What was known stays, and a border close by becomes uncertain.
  if (!good) {
    unsure_ = false;
    if (ms - goodMs_ < 3000 && any_) return false;
    for (int i = 0; i < l.count(); i++) {
      const uint8_t k = l.area(i).kind;
      if (!isRouteLimit(k)) continue;
      const float d = any_ ? s_[i].dist : g.valid ? l.distance(i, g.latitude, g.longitude) : -1;
      // without a position the boat may have moved on since: 5 m/s is a fast fishing boat
      if ((any_ && s_[i].side == 1) || (d >= 0 && d < limitBuffer(k) + (g.valid ? fixErrorM(g) : fminf(20000, (ms - goodMs_) * 0.005f)))) unsure_ = true;
    }
    return false;
  }
  unsure_ = false;
  if (any_ && g.lastUpdateMs == lastFix_) return false;
  any_ = true; lastFix_ = g.lastUpdateMs;
  uncovered_ = !l.covers(g.latitude, g.longitude);
  const float a = g.cogDeg * 0.01745329f, run = g.sogKnots * 0.51444f * MATSYA_LIMIT_AHEAD_MIN * 60;
  const GeoPt here = { g.latitude, g.longitude };
  const GeoPt to = { here.lat + run * cosf(a) / 110570.0, here.lon + run * sinf(a) / (111320.0 * cosf((float)here.lat * 0.01745329f)) };
  bool news = false;
  for (int i = 0; i < l.count(); i++) {
    State& s = s_[i];
    const LimitArea& r = l.area(i);
    if (uncovered_ && !isZone(r.kind)) { s.run = s.nearRun = 0; s.dist = s.ahead = -1; continue; }  // the lines end here, the sea does not
    const bool bad = l.bad(i, here.lat, here.lon);
    const float buf = limitBuffer(r.kind);
    s.dist = l.distance(i, here.lat, here.lon);
    s.ahead = buf > 0 && g.sogKnots > 1.5f ? l.crossing(i, here, to) : -1;

    if (s.side < 0) s.side = 0;  // good until the fixes say otherwise
    // Going in needs a few fixes in a row; going out needs them too, and some distance past the line,
    // so a boat that drifts along a border gets one warning and not a stream of them.
    const bool flip = s.side == 0 ? bad : !bad && s.dist > (isZone(r.kind) ? MATSYA_LIMIT_HYST_ZONE_M : MATSYA_LIMIT_HYST_LINE_M);
    s.run = flip ? (uint8_t)(s.run + 1) : 0;
    if (s.run >= MATSYA_LIMIT_FIXES) {
      s.run = 0;
      s.side = !s.side;
      if (s.side) { s.seen = !isRouteLimit(r.kind); s.left = false; s.near = false; } else s.left = !s.seen;
      // Switched on far outside the 12 NM line: nothing was crossed just now.
      if (!(r.kind == LK_CZ24 || r.kind == LK_TS12) || s.dist < 2000) { note(r, s.side ? LW_ENTER : LW_LEAVE, g, epoch); news = true; }
    }
    if (buf <= 0) continue;
    const bool close = s.side == 0 && !bad && (s.dist < buf || (s.ahead >= 0 && s.ahead < 3 * buf));
    const bool away = s.side == 1 || (s.dist > buf * 1.25f && s.ahead < 0);
    s.nearRun = (s.near ? away : close) ? (uint8_t)(s.nearRun + 1) : 0;
    if (s.nearRun >= MATSYA_LIMIT_FIXES) { s.near = !s.near; s.nearRun = 0; s.nearSeen = false; }
  }
  return news;
}
int LimitWatch::crossed(const Limits& l, bool zones) const {
  int hit = -1;
  for (int i = 0; i < l.count(); i++) {
    const uint8_t k = l.area(i).kind;
    const State& s = s_[i];
    if (isZone(k) != zones || !isRouteLimit(k) || !(s.side == 1 || s.left)) continue;
    if (hit < 0 || (!s.seen && s_[hit].seen) || (s.seen == s_[hit].seen && k < l.area(hit).kind)) hit = i;
  }
  return hit;
}
int LimitWatch::approaching(const Limits& l, bool zones) const {
  int hit = -1;
  for (int i = 0; i < l.count(); i++) {
    const State& s = s_[i];
    if (isZone(l.area(i).kind) != zones || !s.near) continue;
    if (hit < 0 || (!s.nearSeen && s_[hit].nearSeen) || (s.nearSeen == s_[hit].nearSeen && s.dist < s_[hit].dist)) hit = i;
  }
  return hit;
}
int LimitWatch::nearest(const Limits& l) const {
  int hit = -1;
  for (int i = 0; i < l.count(); i++) if (isRouteLimit(l.area(i).kind) && s_[i].dist >= 0 && (hit < 0 || s_[i].dist < s_[hit].dist)) hit = i;
  return hit;
}
void LimitWatch::see(int i, bool near) {
  if (near) s_[i].nearSeen = true; else { s_[i].seen = true; s_[i].left = false; }
}

}  // namespace mui
