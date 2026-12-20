#pragma once
// The fishing part of GET /api/v1/marine_bundle: prediction cells, INCOIS zones and their dates.
// Header only and free of Arduino calls, so the PC tests parse the same JSON with the same code.
#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>
#include "marine_store.h"

namespace spotbundle {

inline int clampInt(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
inline bool inRegion(double lat, double lon) { return lat >= 14.5 && lat <= 21.5 && lon >= 70.0 && lon <= 75.5; }

// "2026-11-25T21:37:48.687168+00:00", "...Z" or without a zone (taken as UTC) -> UTC epoch, 0 when not a date.
inline uint32_t isoEpoch(const char* s) {
  int y, m, d, h = 0, mi = 0, se = 0;
  if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &y, &m, &d, &h, &mi, &se) < 3 || y < 2020 || y > 2100 || m < 1 || m > 12 || d < 1 || d > 31) return 0;
  int off = 0;
  const char* t = strchr(s, 'T');
  if (t) {
    const char* z = strpbrk(t, "+-");
    int oh, om;
    if (z && sscanf(z + 1, "%d:%d", &oh, &om) == 2) off = (oh * 60 + om) * (*z == '-' ? -60 : 60);
  }
  y -= m <= 2;
  const int era = y / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (uint32_t)((int64_t)(era * 146097 + doe - 719468) * 86400 + h * 3600 + mi * 60 + se - off);
}

inline uint8_t parseCells(JsonVariantConst doc, RuntimePhase4Cell* out) {
  uint8_t n = 0;
  for (JsonObjectConst item : doc["cells"].as<JsonArrayConst>()) {
    if (n >= MAX_RUNTIME_CELLS) break;
    const double lat = item["lat"] | 0.0, lon = item["lon"] | 0.0;
    if (!inRegion(lat, lon) || item["prob_tenths"].isNull()) continue;  // no probability: nothing to show, never 0%
    RuntimePhase4Cell& c = out[n++];
    c.lat              = static_cast<float>(lat);
    c.lon              = static_cast<float>(lon);
    c.probTenths       = static_cast<uint16_t>(clampInt(item["prob_tenths"] | 0, 0, 1000));
#if MATSYA_USE_PLOTTER
    c.habPct           = item["hab_pct"].isNull() ? HAB_UNKNOWN : static_cast<uint8_t>(clampInt(item["hab_pct"] | 0, 0, 100));
#else
    c.habPct           = static_cast<uint8_t>(clampInt(item["hab_pct"] | 0, 0, 100));
#endif
    c.tier             = static_cast<uint8_t>(clampInt(item["tier"] | 0, 0, 3));
    c.distKmX10        = static_cast<uint16_t>(clampInt(item["dist_km_x10"] | 0, 0, 5000));
    c.consistencyYears = static_cast<uint8_t>(clampInt(item["consistency_years"] | 0, 0, 5));
    c.chlX100          = item["chl_x100"].isNull() ? CHL_UNKNOWN : static_cast<uint16_t>(clampInt(item["chl_x100"] | 0, 0, 10000));
  }
  return n;
}

inline uint8_t parseZones(JsonVariantConst doc, RuntimePfzPoint* out) {
  uint8_t n = 0;
  for (JsonObjectConst item : doc["pfz"].as<JsonArrayConst>()) {
    if (n >= MAX_RUNTIME_PFZ) break;
    const double lat = item["lat"] | 0.0, lon = item["lon"] | 0.0;
    if (!inRegion(lat, lon)) continue;
    RuntimePfzPoint& p = out[n++];
    strncpy(p.name, item["name"] | "PFZ", sizeof(p.name) - 1);
    p.name[sizeof(p.name) - 1] = '\0';
    p.lat = static_cast<float>(lat);
    p.lon = static_cast<float>(lon);
  }
  return n;
}

inline uint8_t parseNamed(JsonVariantConst doc, RuntimeNamedSpot* out) {
  uint8_t n = 0;
  for (JsonObjectConst item : doc["spots"].as<JsonArrayConst>()) {
    if (n >= MAX_NAMED_SPOTS) break;
    const double lat = item["lat"] | 0.0, lon = item["lon"] | 0.0;
    if (!inRegion(lat, lon)) continue;
    RuntimeNamedSpot& s = out[n++];
    s = RuntimeNamedSpot();
    strncpy(s.id, item["id"] | "", sizeof(s.id) - 1);
    strncpy(s.name, item["name"] | "", sizeof(s.name) - 1);
    s.lat = static_cast<float>(lat);
    s.lon = static_cast<float>(lon);
    s.depthM = item["depth_m"] | 0.0f;
    s.confidencePct = static_cast<uint8_t>(clampInt(item["confidence_pct"] | 0, 0, 100));
  }
  return n;
}

inline SpotMeta parseMeta(JsonVariantConst doc) {
  JsonVariantConst p = doc["provenance"];
  SpotMeta m;
  m.predictedAt = isoEpoch(p["prediction_timestamp"] | "");
  m.pfzIssued   = isoEpoch(p["pfz_issued_at"] | "");
  m.pfzUntil    = isoEpoch(p["pfz_valid_until"] | "");
  m.inputsStale = strcmp(p["prediction_freshness"] | "", "STALE") == 0;
  m.synced      = true;
  m.generatedAt = isoEpoch(doc["generated_at"] | "");
  m.chlAt       = isoEpoch(p["chlorophyll_observed_at"] | "");
  strncpy(m.schema, doc["schema_version"] | "", sizeof(m.schema) - 1);
  m.cellsSent   = static_cast<uint16_t>(doc["cells"].size());
  m.zonesSent   = static_cast<uint16_t>(doc["pfz"].size());
  strncpy(m.model, p["model_version"] | "", sizeof(m.model) - 1);
  strncpy(m.mode, p["prediction_mode"] | "", sizeof(m.mode) - 1);
  return m;
}

}  // namespace spotbundle
