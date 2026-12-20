#pragma once
// Predicted fishing spots. The data itself lives in gMarineStore: the 97 model cells built into the
// firmware or received in a sync, the INCOIS zones and the places the server names. Nothing is predicted here.
#include <stddef.h>
#include <stdint.h>
#include "../marine_store.h"

namespace mui {

enum SpotLevel : uint8_t { SL_LOW, SL_MED, SL_HIGH, SL_ZONE, SL_NAMED, SL_COUNT };  // also the bit in MarineSettings::spotMask
constexpr int ZONE_AT = (int)MAX_RUNTIME_CELLS, NAMED_AT = ZONE_AT + (int)MAX_RUNTIME_PFZ, SPOT_MAX = NAMED_AT + (int)MAX_NAMED_SPOTS;

struct SpotView {
  float lat, lon;
  uint8_t level;
  bool zone;         // INCOIS zone: official position, no score
  bool cell;         // model cell: the score is for its whole 0.25 degree square
  uint16_t prob;     // predicted chance of fishing activity, tenths of a percent. Cells only.
  uint8_t hab;       // habitat score 0..100, or HAB_UNKNOWN
  const char* name;  // zones and named places
};

bool spotAt(int i, SpotView& s);     // i: cells, zones at ZONE_AT, named places at NAMED_AT
int spotFind(float lat, float lon);  // index of the spot at exactly this position, or -1
// The server's own entry for this position, or nullptr. Its best cells are in both lists: one marker is enough.
const RuntimeNamedSpot* namedAt(float lat, float lon);
// Grid name that stays the same from one prediction to the next, e.g. "K7": row A.. from 15.5 N, column from 71 E.
void spotId(float lat, float lon, char* out, size_t n);
// The model predicts the day after it ran: good until that day ends (local time).
uint32_t predictionEnd(uint32_t predictedAt);
bool predictionOld(uint32_t utc);  // also when the age cannot be known
bool zonesOld(uint32_t utc);

// What is kept in flash after a sync.
struct SpotBlob {
  uint32_t magic;
  SpotMeta meta;
  SeaConditions conditions;
  uint8_t cellCount, pfzCount, namedCount;
  RuntimePhase4Cell cells[MAX_RUNTIME_CELLS];
  RuntimePfzPoint pfz[MAX_RUNTIME_PFZ];
  RuntimeNamedSpot named[MAX_NAMED_SPOTS];
  uint32_t crc;
};
void spotsToBlob(SpotBlob& b);
bool spotsFromBlob(const SpotBlob& b);  // checks every count and position before use

}  // namespace mui
