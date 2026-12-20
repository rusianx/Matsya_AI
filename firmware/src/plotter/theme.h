#pragma once
#include "gfx.h"
namespace mui {
struct Theme {
  Color bg, card, ink, mute, line, track;         // pages, cards, text, dividers, gauge track
  Color bar, barInk, barDim;                      // black bars at top and bottom
  Color sel, selInk;                              // highlighted row or tab
  Color deep, d100, d50, d20, d10;                // water by charted depth
  Color land, coast, contour, sound, nochart;     // chart
  Color route, casing, fish, danger;              // magenta route and its outline, fishing areas, rocks
  Color ok, okInk, warn, warnInk, crit, critInk;  // status colours
  Color spotHi, spotMid, spotLow, spotSel;        // predicted fishing spots, and the ring of the chosen one
  Color gTemp, gWind, gWave, gSwell, gCur, gSky, gTrip;
};
enum ThemeId : uint8_t { TH_DAY, TH_NIGHT, TH_RED, TH_COUNT, TH_AUTO = TH_COUNT };  // auto: day between sunrise and sunset, else night
const Theme& theme(uint8_t id);
}  // namespace mui
