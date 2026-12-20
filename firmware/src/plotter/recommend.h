#pragma once
// How the "best nearby" fishing spot is ranked. It only orders predictions the server already made.
//
//   score = (probability / best probability in the package) ^ STRENGTH  *  (1 / (1 + km / HALF_KM)) ^ NEAR
//
// Multiplied, not added: a very weak spot never wins just by being close, nor a strong one that is far away.
// The probability is cells[].prob_tenths. INCOIS zones and other places carry no probability, so they never
// compete with predictions: the closest valid one is offered only when no prediction qualifies.
// The weights are MATSYA_RANK_* in config.h and can be set with build_flags in platformio.ini.
#include <math.h>
#include <stdint.h>
#include "../config.h"

namespace mui {

struct RankWeights {
  float strength = MATSYA_RANK_STRENGTH, nearness = MATSYA_RANK_NEAR;
  float halfKm = MATSYA_RANK_HALF_KM, maxKm = MATSYA_RANK_MAX_KM;
  float landFactor = MATSYA_RANK_LAND_FACTOR, keep = MATSYA_RANK_KEEP;
  uint8_t minTier = MATSYA_RANK_MIN_TIER;
};

// strength: 0..1 against the best of the package; 1 for places without a score. 0 = not eligible.
inline float rankScore(const RankWeights& w, float strength, float km) {
  if (!(strength > 0) || !(km >= 0) || km > w.maxKm) return 0;
  return powf(strength, w.strength) * powf(1 / (1 + km / w.halfKm), w.nearness);
}

enum RecState : uint8_t { RS_OK, RS_NO_GPS, RS_EMPTY, RS_OLD, RS_UNSAFE, RS_NONE };
// What is known about the sea at a spot. From SS_WAVE on, it is not recommended.
enum SpotSafety : uint8_t { SS_OK, SS_UNKNOWN, SS_CAUTION, SS_WAVE, SS_WIND, SS_OFFICIAL, SS_MPA };

}  // namespace mui
