#include "units.h"
#include <math.h>
#include <stdio.h>
namespace mui {
Units gUnits;
float uSpeed(float kt) { return gUnits.kmh ? kt * 1.852f : kt; }
float uTemp(float c) { return gUnits.tempF ? c * 1.8f + 32 : c; }
float uDepth(float m) { return gUnits.depth == DU_FT ? m * 3.28084f : gUnits.depth == DU_FATHOM ? m * 0.546807f : m; }
const char* nSpeed() { return gUnits.kmh ? "km/h" : "kt"; }
const char* nTemp() { return gUnits.tempF ? "\xC2\xB0" "F" : "\xC2\xB0" "C"; }
const char* nDepth() { return gUnits.depth == DU_FT ? "ft" : gUnits.depth == DU_FATHOM ? "fm" : "m"; }
const char* nPres() { return gUnits.mbar ? "mbar" : "hPa"; }  // the same size; only the name differs
const char* nDist() { return gUnits.nm ? "nm" : "km"; }
void fDist(char* out, size_t n, float m, const char** unit) {
  const char* u;
  char v[16];
  if (!gUnits.nm && m < 995) { snprintf(v, sizeof v, "%d", (int)lroundf(m / 10) * 10); u = "m"; }
  else {
    const float k = gUnits.nm ? m / 1852 : m / 1000;
    if (k < 1) snprintf(v, sizeof v, "%.2f", k);
    else if (k < 99.95f) snprintf(v, sizeof v, "%.1f", k);
    else snprintf(v, sizeof v, "%.0f", k);
    u = nDist();
  }
  if (unit) { snprintf(out, n, "%s", v); *unit = u; }
  else snprintf(out, n, "%s %s", v, u);
}
void fDur(char* out, size_t n, uint32_t s) { snprintf(out, n, "%u:%02u", (unsigned)(s / 3600), (unsigned)(s / 60 % 60)); }
uint32_t epochOf(int y, int m, int d, int h, int mi, int s) {
  y -= m <= 2;
  const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (uint32_t)(era * 146097 + doe - 719468) * 86400u + h * 3600 + mi * 60 + s;
}
void civil(uint32_t utc, int& y, int& m, int& d, int& h, int& mi) {
  const uint32_t t = utc + 19800;  // IST = UTC + 5:30
  h = t / 3600 % 24; mi = t / 60 % 60;
  const int z = (int)(t / 86400) + 719468, era = z / 146097, doe = z - era * 146097;
  const int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1; m = mp < 10 ? mp + 3 : mp - 9; y = yoe + era * 400 + (m <= 2);
}
void fClock(char* out, size_t n, uint32_t utc) {
  int y, mo, d, h, mi;
  civil(utc, y, mo, d, h, mi);
  snprintf(out, n, "%02d:%02d", h, mi);
}
const char* const* monthNames() {
  static const char* const k[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  return k;
}
}  // namespace mui
