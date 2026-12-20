#include "weather.h"
#include <math.h>
#include <string.h>
namespace mui {
Weather gWx;
extern const float kWxScale[WX_VARS] = { 10, 1, 10, 10, 10, 1, 1, 10, 10, 10, 1, 100, 10, 1, 100, 10, 1, 100, 1, 10, 100 };

uint32_t crc32(const void* p, size_t n) {
  uint32_t c = 0xFFFFFFFFu;
  for (const uint8_t* b = (const uint8_t*)p; n--; b++) {
    c ^= *b;
    for (int i = 0; i < 8; i++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
  }
  return ~c;
}
bool Weather::load(const void* data, size_t n) {
  const WxPack* q = (const WxPack*)data;
  if (!data || n != sizeof(WxPack) || q->magic != 0x3458574Du || q->version != 1) return false;
  if (q->hours != WX_HOURS || q->vars != WX_VARS || q->districts != WX_DISTRICTS) return false;
  if (q->headerSize != offsetof(WxPack, v) || q->t0 % 3600) return false;
  if (crc32(data, offsetof(WxPack, crc)) != q->crc) return false;
  if (data != &p_) memcpy(&p_, data, sizeof p_);
  p_.warnText[63] = p_.warnSource[23] = 0;
  for (auto& d : p_.d) d.name[11] = 0;
  ok_ = true;
  return true;
}
void Weather::clear() { memset(&p_, 0, sizeof p_); ok_ = false; }
void Weather::setPlace(double lat, double lon) {
  if (!ok_) return;
  float best = 1e9f;
  for (int i = 0; i < WX_DISTRICTS; i++) {
    const float a = (float)(lat - p_.d[i].lat), o = (float)(lon - p_.d[i].lon) * 0.95f, d = a * a + o * o;
    if (d < best) { best = d; dist_ = i; }
  }
}
bool Weather::at(WxVar v, uint32_t utc, float& out) const {
  if (!covers(utc)) return false;
  const int16_t r = p_.v[dist_][v][(utc - p_.t0) / 3600];
  if (r == WX_NA) return false;
  out = r / kWxScale[v];
  return true;
}
WxStat Weather::stat(WxVar v, uint32_t utc, int a, int b) const {
  WxStat s = { false, 0, -1e9f, 1e9f };
  int n = 0;
  for (int h = a; h < b; h++) {
    float x;
    if ((h < 0 && utc < (uint32_t)(-h) * 3600u) || !at(v, utc + h * 3600, x)) continue;
    s.avg += x; n++;
    if (x > s.hi) s.hi = x;
    if (x < s.lo) s.lo = x;
  }
  // half the hours must be there before an average or maximum means anything
  s.ok = n * 2 >= b - a && n > 0;
  if (n) s.avg /= n;
  return s;
}
WarnLevel Weather::warning(uint32_t utc) const {
  if (!ok_ || !utc) return WARN_UNKNOWN;
  if (p_.warn >= WARN_CAUTION) {
    if (!p_.warnUntil || utc < p_.warnUntil) return (WarnLevel)(p_.warn > 3 ? 3 : p_.warn);
    return WARN_UNKNOWN;  // it ran out and nothing newer has been synced
  }
  return stale(utc) ? WARN_UNKNOWN : (WarnLevel)p_.warn;
}
Tx wxCodeText(int c) {
  if (c == 0) return T_WX_CLEAR;
  if (c <= 2) return T_WX_PARTLY;
  if (c == 3) return T_WX_CLOUDY;
  if (c <= 48) return T_WX_FOG;
  if (c <= 67 || (c >= 71 && c <= 77)) return T_WX_RAIN;
  if (c <= 86) return T_WX_SHOWERS;
  return T_WX_STORM;
}
Tx seaStateText(float m) {  // Douglas / WMO 3700 bands
  return m < 0.1f ? T_SEA0 : m < 0.5f ? T_SEA1 : m < 1.25f ? T_SEA2 : m < 2.5f ? T_SEA3 : m < 4 ? T_SEA4 : T_SEA5;
}
void sunTimes(double lat, double lon, uint32_t utc, uint32_t& rise, uint32_t& set) {
  const double R = 0.017453292519943295;
  const double day0 = floor((utc + 19800.0) / 86400.0) * 86400.0 - 19800.0;  // local midnight
  const double n = floor((day0 + 43200.0) / 86400.0 + 2440587.5 - 2451545.0 + 0.0008 + 0.5);
  const double js = n - lon / 360.0;
  const double M = fmod(357.5291 + 0.98560028 * js, 360.0) * R;
  const double C = 1.9148 * sin(M) + 0.02 * sin(2 * M) + 0.0003 * sin(3 * M);
  const double lam = fmod(M / R + C + 180 + 102.9372, 360.0) * R;
  const double tr = 2451545.0 + js + 0.0053 * sin(M) - 0.0069 * sin(2 * lam);
  const double dec = asin(sin(lam) * sin(23.44 * R));
  const double w = acos((sin(-0.833 * R) - sin(lat * R) * sin(dec)) / (cos(lat * R) * cos(dec))) / R;
  rise = (uint32_t)((tr - w / 360.0 - 2440587.5) * 86400.0 + 0.5);
  set = (uint32_t)((tr + w / 360.0 - 2440587.5) * 86400.0 + 0.5);
}
}  // namespace mui
