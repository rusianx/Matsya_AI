#include "marine_store.h"
#include "nav_engine.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef ARDUINO
#include <SD.h>
#endif

MarineRuntimeStore gMarineStore;

MarineRuntimeStore::MarineRuntimeStore()
  : cellCount(0), pfzCount(0), namedCount(0) {
  std::memset(named, 0, sizeof(named));
  std::memset(cells, 0, sizeof(cells));
  std::memset(pfzPoints, 0, sizeof(pfzPoints));
}

void MarineRuntimeStore::initFromEmbeddedFallback() {
  meta = SpotMeta();
  meta.predictedAt = PHASE4_PREDICTED_AT;
  meta.inputsStale = true;
  std::strcpy(meta.model, "Phase4_SpatioOcean_v1");
  std::strcpy(meta.mode, "seasonal_climatology");
  meta.cellsSent = PHASE4_CELL_COUNT;
  namedCount = 0;
#if MATSYA_USE_PLOTTER
  conditions = SeaConditions();
#endif
  cellCount = PHASE4_CELL_COUNT;
  for (size_t i = 0; i < PHASE4_CELL_COUNT; ++i) {
    cells[i].lat              = kPhase4Cells[i].lat;
    cells[i].lon              = kPhase4Cells[i].lon;
    cells[i].probTenths       = kPhase4Cells[i].probTenths;
    cells[i].habPct           = kPhase4Cells[i].habPct;
    cells[i].tier             = kPhase4Cells[i].tier;
    cells[i].distKmX10        = kPhase4Cells[i].distKmX10;
    cells[i].chlX100          = CHL_UNKNOWN;
    cells[i].consistencyYears = 0; // Not present in compact flash table; populated on sync when available
  }

  pfzCount = (PFZ_SAMPLE_COUNT <= MAX_RUNTIME_PFZ) ? PFZ_SAMPLE_COUNT : static_cast<uint8_t>(MAX_RUNTIME_PFZ);
  for (size_t i = 0; i < pfzCount; ++i) {
    std::strncpy(pfzPoints[i].name, kPfzSamples[i].name, sizeof(pfzPoints[i].name) - 1);
    pfzPoints[i].name[sizeof(pfzPoints[i].name) - 1] = '\0';
    pfzPoints[i].lat = kPfzSamples[i].lat;
    pfzPoints[i].lon = kPfzSamples[i].lon;
  }
}

uint8_t MarineRuntimeStore::highCellCount() const {
  uint8_t count = 0;
  for (uint8_t i = 0; i < cellCount; ++i) {
    if (cells[i].tier == 3) {
      ++count;
    }
  }
  return count;
}

size_t MarineRuntimeStore::findNearestCell(double lat, double lon) const {
  if (cellCount == 0) return 0;
  size_t bestIdx = 0;
  double bestD   = 1e12;
  for (size_t i = 0; i < cellCount; ++i) {
    double d = NavMath::haversineDistanceMeters(lat, lon, cells[i].lat, cells[i].lon);
    if (d < bestD) {
      bestD   = d;
      bestIdx = i;
    }
  }
  return bestIdx;
}

size_t MarineRuntimeStore::findNearestLandingCentre(double lat, double lon, float& outDistM, float& outBearingDeg) const {
  size_t bestIdx = 0;
  double bestD   = 1e12;
  for (size_t i = 0; i < LANDING_CENTRE_COUNT; ++i) {
    double d = NavMath::haversineDistanceMeters(lat, lon, kLandingCentres[i].lat, kLandingCentres[i].lon);
    if (d < bestD) {
      bestD   = d;
      bestIdx = i;
    }
  }
  outDistM      = static_cast<float>(bestD);
  outBearingDeg = NavMath::computeTrueBearingDeg(lat, lon, kLandingCentres[bestIdx].lat, kLandingCentres[bestIdx].lon);
  return bestIdx;
}

const char* MarineRuntimeStore::filterLabel(uint8_t filterMode) {
  static const char* const kLabels[MFILT_COUNT] = {
    "ALL", "HIGH", "<=5KM", "<=10KM", "<=25KM", "HAB", "NEAR"
  };
  return kLabels[(filterMode < MFILT_COUNT) ? filterMode : 0];
}

uint8_t MarineRuntimeStore::buildFilteredList(
    uint8_t filterMode,
    double boatLat,
    double boatLon,
    uint8_t* outIdx,
    uint8_t maxOut) const {
  if (!outIdx || maxOut == 0 || cellCount == 0) return 0;

  float distKm[MAX_RUNTIME_CELLS];
  uint8_t n = 0;
  for (uint8_t i = 0; i < cellCount && n < maxOut; ++i) {
    float dk = static_cast<float>(NavMath::haversineDistanceMeters(boatLat, boatLon, cells[i].lat, cells[i].lon) * 0.001);
    distKm[i] = dk;

    bool keep = true;
    if (filterMode == MFILT_HIGH)       keep = (cells[i].tier == 3);
    else if (filterMode == MFILT_5KM)   keep = (dk <= 5.0f);
    else if (filterMode == MFILT_10KM)  keep = (dk <= 10.0f);
    else if (filterMode == MFILT_25KM)  keep = (dk <= 25.0f);

    if (keep) {
      outIdx[n++] = i;
    }
  }

  for (uint8_t i = 0; i + 1 < n; ++i) {
    for (uint8_t j = i + 1; j < n; ++j) {
      const RuntimePhase4Cell& a = cells[outIdx[i]];
      const RuntimePhase4Cell& b = cells[outIdx[j]];
      bool swap = false;
      if (filterMode == MFILT_BEST_HAB) {
        if (b.habPct > a.habPct || (b.habPct == a.habPct && b.probTenths > a.probTenths)) swap = true;
      } else if (filterMode == MFILT_CLOSEST) {
        if (distKm[outIdx[j]] < distKm[outIdx[i]]) swap = true;
      } else {
        if (b.probTenths > a.probTenths || (b.probTenths == a.probTenths && b.habPct > a.habPct)) swap = true;
      }
      if (swap) {
        uint8_t tmp = outIdx[i];
        outIdx[i]   = outIdx[j];
        outIdx[j]   = tmp;
      }
    }
  }
  return n;
}

FishingRecommendation MarineRuntimeStore::recommendBestZone(double boatLat, double boatLon) const {
  FishingRecommendation rec;
  rec.cellIdx   = 0;
  rec.distKm    = 0.0f;
  rec.reason[0] = '\0';
  rec.valid     = false;
  if (cellCount == 0) return rec;

  float bestScore = -1.0f;
  for (uint8_t i = 0; i < cellCount; ++i) {
    const RuntimePhase4Cell& c = cells[i];
    float dk = static_cast<float>(NavMath::haversineDistanceMeters(boatLat, boatLon, c.lat, c.lon) * 0.001);
    float act = static_cast<float>(c.probTenths) * 0.1f;
    float habFactor = 0.5f + 0.5f * (static_cast<float>(c.habPct) / 100.0f);
    float score = (act * habFactor) / (1.0f + dk / 25.0f);
    if (score > bestScore) {
      bestScore   = score;
      rec.cellIdx = i;
      rec.distKm  = dk;
      rec.valid   = true;
    }
  }

  if (rec.valid) {
    const RuntimePhase4Cell& best = cells[rec.cellIdx];
    if (best.tier == 3 && rec.distKm <= 25.0f) {
      std::snprintf(rec.reason, sizeof(rec.reason), "High act + within 25km");
    } else if (best.probTenths >= 200) {
      std::snprintf(rec.reason, sizeof(rec.reason), "Highest activity & score");
    } else if (best.habPct >= 75) {
      std::snprintf(rec.reason, sizeof(rec.reason), "Strong habitat + proximity");
    } else {
      std::snprintf(rec.reason, sizeof(rec.reason), "Best act/distance balance");
    }
  }
  return rec;
}

#ifdef ARDUINO

struct __attribute__((packed)) SdTileHeader {
  uint32_t magic;    // 'MTSY' = 0x5953544D
  uint16_t width;    // expected 240
  uint16_t height;   // expected 232
  float    minLat;
  float    maxLat;
  float    minLon;
  float    maxLon;
};

bool MarineRuntimeStore::tryDrawSdBasemapTile(
    TFT_eSprite& strip,
    int16_t oy,
    int16_t mapY,
    int16_t mapW,
    int16_t mapH,
    float minLat,
    float maxLat,
    float minLon,
    float maxLon,
    uint8_t zoomIdx,
    bool sdReady) {
  if (!sdReady || zoomIdx != 0) {
    return false;
  }

  SpiBusGuard guard(SPI_DEV_SD);
  if (!guard.acquired()) {
    return false;
  }

  char path[32];
  std::snprintf(path, sizeof(path), "/tiles/maha_z%u.rgb565", static_cast<unsigned>(zoomIdx));
  if (!SD.exists(path)) {
    return false;
  }

  File f = SD.open(path, FILE_READ);
  if (!f) {
    return false;
  }

  SdTileHeader hdr{};
  if (f.read(reinterpret_cast<uint8_t*>(&hdr), sizeof(hdr)) != sizeof(hdr)) {
    f.close();
    return false;
  }

  if (hdr.magic != 0x5953544DU || hdr.width != static_cast<uint16_t>(mapW) ||
      hdr.height != static_cast<uint16_t>(mapH)) {
    f.close();
    return false;
  }

  if (std::fabs(hdr.minLat - minLat) > 0.05f || std::fabs(hdr.maxLat - maxLat) > 0.05f ||
      std::fabs(hdr.minLon - minLon) > 0.05f || std::fabs(hdr.maxLon - maxLon) > 0.05f) {
    f.close();
    return false;
  }

  uint16_t rowBuf[240];
  if (mapW > 240) {
    f.close();
    return false;
  }

  const size_t rowBytes = static_cast<size_t>(mapW) * sizeof(uint16_t);
  for (int16_t r = 0; r < mapH; ++r) {
    int16_t destY = (mapY + r) - oy;
    if (destY < 0 || destY >= 160) continue;
    f.seek(sizeof(SdTileHeader) + static_cast<size_t>(r) * rowBytes);
    if (f.read(reinterpret_cast<uint8_t*>(rowBuf), rowBytes) == rowBytes) {
      strip.pushImage(0, destY, mapW, 1, rowBuf);
    }
  }
  f.close();
  return true;
}
#endif
