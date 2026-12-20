#pragma once
// Hourly weather synced from the backend (GET /api/v1/marine_weather.bin, format "MWX4").
// 24 past hours + 48 forecast hours, five coastal districts. Missing hours stay missing (WX_NA);
// nothing is filled in, scaled or repeated.
#include <stdint.h>
#include <stddef.h>
#include "gen_strings.h"
namespace mui {

enum WxVar : uint8_t {  // order and scale are the wire format; see backend/app/services/marine_weather_pack.py
  WX_AIR, WX_HUM, WX_PRES, WX_VIS, WX_RAIN, WX_CODE, WX_CLOUD, WX_UV, WX_WIND, WX_GUST, WX_WDIR,
  WX_WAVE, WX_WPER, WX_WAVEDIR, WX_SWH, WX_SWP, WX_SWD, WX_CUR, WX_CURD, WX_SST, WX_LEVEL, WX_VARS
};
constexpr int WX_HOURS = 72, WX_DISTRICTS = 5;
constexpr int16_t WX_NA = -32768;
extern const float kWxScale[WX_VARS];

enum WarnLevel : uint8_t { WARN_UNKNOWN = 0, WARN_NONE = 1, WARN_CAUTION = 2, WARN_SEVERE = 3 };

#pragma pack(push, 1)
struct WxPack {
  uint32_t magic;  // "MWX4"
  uint16_t version, headerSize;
  uint32_t t0;         // UTC epoch of the first hour
  uint32_t generated;  // UTC epoch when the backend fetched the forecast
  uint16_t hours, vars, districts;
  uint8_t warn, flags;   // WarnLevel; bit 0 marine data ok, bit 1 air data ok, bit 7 demo data
  uint32_t warnUntil;    // UTC epoch or 0
  char warnText[64], warnSource[24];
  struct District { char name[12]; float lat, lon; } d[WX_DISTRICTS];
  int16_t v[WX_DISTRICTS][WX_VARS][WX_HOURS];
  uint32_t crc;  // CRC-32 of every byte before it
};
#pragma pack(pop)

uint32_t crc32(const void* p, size_t n);

struct WxStat { bool ok; float avg, hi, lo; };

class Weather {
 public:
  bool load(const void* data, size_t n);  // checks size, magic, layout and CRC before accepting
  void clear();
  bool has() const { return ok_; }
  bool demo() const { return ok_ && (p_.flags & 0x80); }
  const WxPack& pack() const { return p_; }

  void setPlace(double lat, double lon);  // picks the nearest district point
  int district() const { return dist_; }

  // Value for the hour containing `utc`. False when not synced, outside the pack, or missing.
  bool at(WxVar v, uint32_t utc, float& out) const;
  // Over hours [utc + fromH, utc + toH)
  WxStat stat(WxVar v, uint32_t utc, int fromH, int toH) const;
  bool covers(uint32_t utc) const { return ok_ && utc >= p_.t0 && utc < p_.t0 + 3600u * WX_HOURS; }
  // Older than 12 h or past its hours: values are still shown, marked OLD.
  bool stale(uint32_t utc) const { return !covers(utc) || (utc > p_.generated && utc - p_.generated > 12 * 3600u); }
  uint32_t ageSec(uint32_t utc) const { return ok_ && utc > p_.generated ? utc - p_.generated : 0; }
  WarnLevel warning(uint32_t utc) const;

 private:
  WxPack p_ = {};
  bool ok_ = false;
  int dist_ = 1;
};
extern Weather gWx;

Tx wxCodeText(int wmo);
Tx seaStateText(float waveM);
// Sunrise and sunset (UTC epoch) for the local day containing utc. Calculated, not synced.
void sunTimes(double lat, double lon, uint32_t utc, uint32_t& rise, uint32_t& set);
}  // namespace mui
