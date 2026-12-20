#pragma once
// All unit conversion and number formatting. Inputs are always knots, metres, deg C, hPa.
#include "gfx.h"
namespace mui {
enum DepthUnit : uint8_t { DU_M, DU_FT, DU_FATHOM, DU_COUNT };
struct Units {
  bool tempF = false, kmh = false, nm = false, mbar = false;
  uint8_t depth = DU_M;
};
extern Units gUnits;

float uSpeed(float kt);
float uTemp(float c);
float uDepth(float m);
const char* nSpeed();  // unit names
const char* nTemp();
const char* nDepth();
const char* nPres();
const char* nDist();
// "850 m", "4.2 km", "12 nm". Splits number and unit when unit != nullptr.
void fDist(char* out, size_t n, float m, const char** unit = nullptr);
void fDur(char* out, size_t n, uint32_t sec);  // 2:05 (h:mm)
// UTC epoch -> local (IST) clock "14:05" and date parts
void fClock(char* out, size_t n, uint32_t utc);
void civil(uint32_t utc, int& y, int& mo, int& d, int& h, int& mi);
uint32_t epochOf(int y, int mo, int d, int h, int mi, int s);  // UTC in, UTC out
const char* const* monthNames();
}  // namespace mui
