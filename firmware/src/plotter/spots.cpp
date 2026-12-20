#include "spots.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace mui {

bool spotAt(int i, SpotView& s) {
  if (i >= 0 && i < gMarineStore.cellCount) {
    const RuntimePhase4Cell& c = gMarineStore.cells[i];
    s.lat = c.lat; s.lon = c.lon; s.zone = false; s.cell = true;
    s.level = c.tier >= 3 ? SL_HIGH : c.tier == 2 ? SL_MED : SL_LOW;  // tiers come from the model's own threshold
    s.prob = c.probTenths; s.hab = c.habPct; s.name = "";
    return true;
  }
  if (i >= NAMED_AT) {
    if (i - NAMED_AT >= gMarineStore.namedCount) return false;
    const RuntimeNamedSpot& q = gMarineStore.named[i - NAMED_AT];
    for (int j = 0; j < gMarineStore.cellCount; j++) if (fabsf(gMarineStore.cells[j].lat - q.lat) < 1e-4f && fabsf(gMarineStore.cells[j].lon - q.lon) < 1e-4f) return false;
    s.lat = q.lat; s.lon = q.lon; s.zone = s.cell = false; s.level = SL_NAMED;
    s.prob = 0; s.hab = HAB_UNKNOWN; s.name = q.name;
    return true;
  }
  const int k = i - ZONE_AT;
  if (k < 0 || k >= gMarineStore.pfzCount) return false;
  const RuntimePfzPoint& p = gMarineStore.pfzPoints[k];
  s.lat = p.lat; s.lon = p.lon; s.zone = true; s.cell = false; s.level = SL_ZONE;
  s.prob = 0; s.hab = HAB_UNKNOWN; s.name = p.name;
  return true;
}
int spotFind(float lat, float lon) {
  SpotView s;
  for (int i = 0; i < SPOT_MAX; i++) if (spotAt(i, s) && fabsf(s.lat - lat) < 1e-4f && fabsf(s.lon - lon) < 1e-4f) return i;
  return -1;
}
const RuntimeNamedSpot* namedAt(float lat, float lon) {
  for (int i = 0; i < gMarineStore.namedCount; i++) {
    const RuntimeNamedSpot& q = gMarineStore.named[i];
    if (fabsf(q.lat - lat) < 1e-4f && fabsf(q.lon - lon) < 1e-4f) return &q;
  }
  return nullptr;
}
void spotId(float lat, float lon, char* out, size_t n) {
  const int row = (int)floorf((lat - 15.5f) * 4), col = (int)floorf((lon - 71.0f) * 4) + 1;
  if (row >= 0 && row < 26 && col > 0) snprintf(out, n, "%c%d", 'A' + row, col);
  else snprintf(out, n, "%.2f/%.2f", lat, lon);
}
uint32_t predictionEnd(uint32_t at) { return at ? ((at + 19800u) / 86400u + 2) * 86400u - 19800u : 0; }
bool predictionOld(uint32_t utc) {
  const SpotMeta& m = gMarineStore.meta;
  return !utc || !m.predictedAt || m.inputsStale || utc >= predictionEnd(m.predictedAt) || utc + 86400u < m.predictedAt;
}
bool zonesOld(uint32_t utc) { return !utc || !gMarineStore.meta.pfzUntil || utc > gMarineStore.meta.pfzUntil; }

void spotsToBlob(SpotBlob& b) {
  memset((void*)&b, 0, sizeof b);
  b.meta = gMarineStore.meta;
  b.conditions = gMarineStore.conditions;
  b.namedCount = gMarineStore.namedCount;
  memcpy(b.named, gMarineStore.named, b.namedCount * sizeof b.named[0]);
  b.cellCount = gMarineStore.cellCount; b.pfzCount = gMarineStore.pfzCount;
  memcpy(b.cells, gMarineStore.cells, b.cellCount * sizeof b.cells[0]);
  memcpy(b.pfz, gMarineStore.pfzPoints, b.pfzCount * sizeof b.pfz[0]);
}
bool spotsFromBlob(const SpotBlob& b) {
  if (!b.cellCount || b.cellCount > MAX_RUNTIME_CELLS || b.pfzCount > MAX_RUNTIME_PFZ || b.namedCount > MAX_NAMED_SPOTS) return false;
  auto ok = [](float la, float lo) { return la >= 14 && la <= 22 && lo >= 69 && lo <= 76; };
  for (int i = 0; i < b.cellCount; i++) if (!ok(b.cells[i].lat, b.cells[i].lon)) return false;
  for (int i = 0; i < b.pfzCount; i++) if (!ok(b.pfz[i].lat, b.pfz[i].lon)) return false;
  for (int i = 0; i < b.namedCount; i++) if (!ok(b.named[i].lat, b.named[i].lon)) return false;
  gMarineStore.conditions = b.conditions;
  gMarineStore.namedCount = b.namedCount;
  memcpy(gMarineStore.named, b.named, sizeof b.named);
  for (RuntimeNamedSpot& q : gMarineStore.named) q.id[sizeof q.id - 1] = q.name[sizeof q.name - 1] = 0;
  gMarineStore.meta = b.meta;
  gMarineStore.meta.schema[sizeof b.meta.schema - 1] = 0;
  gMarineStore.meta.model[sizeof b.meta.model - 1] = gMarineStore.meta.mode[sizeof b.meta.mode - 1] = 0;
  gMarineStore.cellCount = b.cellCount; gMarineStore.pfzCount = b.pfzCount;
  memcpy(gMarineStore.cells, b.cells, b.cellCount * sizeof b.cells[0]);
  memcpy(gMarineStore.pfzPoints, b.pfz, b.pfzCount * sizeof b.pfz[0]);
  for (int i = 0; i < b.pfzCount; i++) gMarineStore.pfzPoints[i].name[sizeof b.pfz[0].name - 1] = 0;
  return true;
}

}  // namespace mui
