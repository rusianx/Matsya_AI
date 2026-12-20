#include "safety_gate.h"
#include "nav_engine.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

SafetyGateManager gSafetyGate;

namespace {

struct CoastVertex {
  float lat;
  float lon;
};

// Independent Maharashtra coastline polyline (Dahanu -> Terekhol)
static const CoastVertex kSafetyCoast[] = {
  {20.22f, 72.73f},
  {19.97f, 72.74f},
  {19.65f, 72.73f},
  {19.35f, 72.78f},
  {19.12f, 72.81f},
  {18.92f, 72.82f},
  {18.65f, 72.87f},
  {18.30f, 72.96f},
  {17.90f, 73.02f},
  {17.45f, 73.18f},
  {16.99f, 73.28f},
  {16.65f, 73.32f},
  {16.35f, 73.37f},
  {16.05f, 73.46f},
  {15.86f, 73.62f},
  {15.72f, 73.68f}
};
static constexpr size_t kSafetyCoastN = sizeof(kSafetyCoast) / sizeof(kSafetyCoast[0]);

struct ProtectedZoneDef {
  const char* name;
  float       lat;
  float       lon;
  float       radiusM;
};

static const ProtectedZoneDef kProtectedZones[] = {
  {"Malvan Marine Sanct",  16.054f, 73.462f, 2200.0f},
  {"Thane Flamingo Sanct", 19.152f, 72.952f, 2500.0f},
  {"Vengurla Rocks",       15.888f, 73.462f, 1800.0f},
  {"Angria Reef Shallow",  16.450f, 72.050f, 5000.0f}
};
static constexpr size_t kProtectedZoneN = sizeof(kProtectedZones) / sizeof(kProtectedZones[0]);

float pointToSegmentMeters(double pLat, double pLon, double aLat, double aLon, double bLat, double bLon) {
  const double cosLat = cos(pLat * 0.017453292519943295);
  const double mPerLat = 111132.95;
  const double mPerLon = 111319.49 * cosLat;

  const double ax = (aLon - pLon) * mPerLon;
  const double ay = (aLat - pLat) * mPerLat;
  const double bx = (bLon - pLon) * mPerLon;
  const double by = (bLat - pLat) * mPerLat;

  const double dx = bx - ax;
  const double dy = by - ay;
  const double len2 = dx * dx + dy * dy;
  double t = 0.0;
  if (len2 > 1e-6) {
    t = -(ax * dx + ay * dy) / len2;
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
  }
  const double cx = ax + t * dx;
  const double cy = ay + t * dy;
  return static_cast<float>(sqrt(cx * cx + cy * cy));
}

void copySafeStr(char* dst, size_t cap, const char* src) {
  if (!dst || cap == 0) return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  strncpy(dst, src, cap - 1);
  dst[cap - 1] = '\0';
}

} // namespace

SafetyGateManager::SafetyGateManager() {
  reset();
}

void SafetyGateManager::reset() {
  memset(active_, 0, sizeof(active_));
  activeCount_ = 0;
  memset(history_, 0, sizeof(history_));
  historyHead_ = 0;
  historyCount_ = 0;
  memset(wasActive_, 0, sizeof(wasActive_));
  memset(prevSeverity_, 0, sizeof(prevSeverity_));
  memset(acked_, 0, sizeof(acked_));
  memset(firstRaisedMs_, 0, sizeof(firstRaisedMs_));
  lastCoastDistM_ = -1.0f;
}

float SafetyGateManager::computeCoastDistanceMeters(double lat, double lon) {
  float minD = 1e9f;
  for (size_t i = 0; i + 1 < kSafetyCoastN; ++i) {
    const float d = pointToSegmentMeters(
        lat, lon,
        kSafetyCoast[i].lat, kSafetyCoast[i].lon,
        kSafetyCoast[i + 1].lat, kSafetyCoast[i + 1].lon);
    if (d < minD) minD = d;
  }
  return minD;
}

bool SafetyGateManager::isPointEastOfCoast(double lat, double lon) {
  if (lat < 15.65 || lat > 20.30) return false;
  for (size_t i = 0; i + 1 < kSafetyCoastN; ++i) {
    const double latA = kSafetyCoast[i].lat;
    const double lonA = kSafetyCoast[i].lon;
    const double latB = kSafetyCoast[i + 1].lat;
    const double lonB = kSafetyCoast[i + 1].lon;
    if ((lat <= latA && lat >= latB) || (lat >= latA && lat <= latB)) {
      const double denom = (latB - latA);
      const double frac = (fabs(denom) > 1e-6) ? ((lat - latA) / denom) : 0.0;
      const double coastLon = lonA + frac * (lonB - lonA);
      return lon > (coastLon + 0.002); // ~200m inland of coastline segment
    }
  }
  return false;
}

bool SafetyGateManager::protectedAreaAt(int i, const char*& name, float& lat, float& lon, float& radiusM) {
  if (i < 0 || i >= (int)kProtectedZoneN) return false;
  name = kProtectedZones[i].name;
  lat = kProtectedZones[i].lat;
  lon = kProtectedZones[i].lon;
  radiusM = kProtectedZones[i].radiusM;
  return true;
}

bool SafetyGateManager::isInsideProtectedArea(double lat, double lon, char* outName, size_t outCap) {
  for (size_t i = 0; i < kProtectedZoneN; ++i) {
    const float d = NavMath::haversineDistanceMeters(lat, lon, kProtectedZones[i].lat, kProtectedZones[i].lon);
    if (d <= kProtectedZones[i].radiusM) {
      copySafeStr(outName, outCap, kProtectedZones[i].name);
      return true;
    }
  }
  return false;
}

const char* SafetyGateManager::severityLabel(uint8_t sev) {
  switch (sev) {
    case SG_CRITICAL: return "CRIT";
    case SG_WARNING:  return "WARN";
    default:          return "INFO";
  }
}

void SafetyGateManager::pushHistory(const SafetyAlertRecord& rec) {
  history_[historyHead_] = rec;
  historyHead_ = static_cast<uint8_t>((historyHead_ + 1) % MAX_HISTORY);
  if (historyCount_ < MAX_HISTORY) {
    historyCount_++;
  }
}

void SafetyGateManager::raiseCondition(
    uint8_t code,
    uint8_t severity,
    const char* title,
    const char* detail,
    const char* action,
    uint32_t nowMs) {
  if (code == SGC_NONE || code >= SGC_COUNT) return;

  const bool newlyRaised = !wasActive_[code];
  const bool escalated = wasActive_[code] && (severity > prevSeverity_[code]);
  if (newlyRaised) {
    firstRaisedMs_[code] = nowMs;
    acked_[code] = false;
  } else if (escalated) {
    acked_[code] = false;
  }

  SafetyAlertRecord rec;
  memset(&rec, 0, sizeof(rec));
  rec.code = code;
  rec.severity = severity;
  rec.active = true;
  rec.acknowledged = acked_[code];
  rec.raisedAtMs = firstRaisedMs_[code];
  rec.updatedAtMs = nowMs;
  copySafeStr(rec.title, sizeof(rec.title), title);
  copySafeStr(rec.detail, sizeof(rec.detail), detail);
  copySafeStr(rec.action, sizeof(rec.action), action);

  if (newlyRaised || escalated) {
    pushHistory(rec);
  }

  wasActive_[code] = true;
  prevSeverity_[code] = severity;

  if (activeCount_ < MAX_ACTIVE) {
    active_[activeCount_++] = rec;
  }
}

void SafetyGateManager::evaluate(
    const GpsFix& gps,
    const CompassState& compass,
    const MarineBundle& bundle,
    bool sdPresent,
    uint8_t syncFailures,
    const char* syncErr,
    float maxWaveM,
    float maxWindKnots,
    bool mobActive,
    bool anchorAlarm,
    float anchorDriftM,
    double targetLat,
    double targetLon,
    bool targetValid,
    uint32_t nowMs,
    const SafetyExtra* extra) {
  bool seenThisPass[SGC_COUNT];
  memset(seenThisPass, 0, sizeof(seenThisPass));
  activeCount_ = 0;

  char detail[48];

  // 1. Man Overboard (highest operational emergency)
  if (mobActive) {
    seenThisPass[SGC_MOB_ACTIVE] = true;
    raiseCondition(
        SGC_MOB_ACTIVE, SG_CRITICAL,
        "MAN OVERBOARD",
        "MOB beacon active on chart",
        "Steer back to MOB marker",
        nowMs);
  }

  // 2. Anchor Watch drag alarm
  if (anchorAlarm) {
    seenThisPass[SGC_ANCHOR_DRAG] = true;
    snprintf(detail, sizeof(detail), "Drift %.0f m outside watch circle", anchorDriftM);
    raiseCondition(
        SGC_ANCHOR_DRAG, SG_CRITICAL,
        "ANCHOR DRAG",
        detail,
        "Check ground tackle & engine",
        nowMs);
  }

  // 3. GPS fix availability, staleness, HDOP & jump filter
  if (!gps.valid) {
    seenThisPass[SGC_GPS_LOST] = true;
    snprintf(detail, sizeof(detail), "Sats:%u Wait open sky fix", gps.satellites);
    raiseCondition(
        SGC_GPS_LOST, SG_WARNING,
        "NO GPS FIX",
        detail,
        "Keep clear of hazards",
        nowMs);
  } else {
    if (gps.ageMs > 5000UL) {
      seenThisPass[SGC_GPS_STALE] = true;
      snprintf(detail, sizeof(detail), "Fix age %.1fs > 5s", gps.ageMs / 1000.0f);
      raiseCondition(
          SGC_GPS_STALE, SG_WARNING,
          "GPS DATA STALE",
          detail,
          "Verify UART2 RX/TX & antenna",
          nowMs);
    }
    if (gps.hdopDegraded) {
      seenThisPass[SGC_HDOP_DEGRADED] = true;
      snprintf(detail, sizeof(detail), "HDOP %.1f exceeds threshold", gps.hdop);
      raiseCondition(
          SGC_HDOP_DEGRADED, SG_WARNING,
          "LOW GPS ACCURACY",
          detail,
          "Widen passage margin",
          nowMs);
    }
  }

  if (gps.positionJump) {
    seenThisPass[SGC_GPS_JUMP] = true;
    raiseCondition(
        SGC_GPS_JUMP, SG_INFO,
        "GPS GLITCH FILTERED",
        "Sudden >250m position jump ignored",
        "Holding previous valid fix",
        nowMs);
  }

  // 4. Independent Sea & Weather safety rules (never trusts ML status alone)
  const SeaConditions& cond = bundle.conditions;
  const float waveThr = (maxWaveM > 0.5f) ? maxWaveM : 2.0f;
  if (cond.hasLiveWave && cond.waveHeightM >= waveThr) {
    const bool crit = (cond.waveHeightM >= (waveThr + 0.7f));
    seenThisPass[SGC_HIGH_WAVE] = true;
    snprintf(detail, sizeof(detail), "Wave %.1fm >= %.1fm limit", cond.waveHeightM, waveThr);
    raiseCondition(
        SGC_HIGH_WAVE, crit ? SG_CRITICAL : SG_WARNING,
        crit ? "SEVERE SWELL" : "HIGH WAVE WARN",
        detail,
        crit ? "Seek nearest harbour shelter" : "Reduce speed; monitor swell",
        nowMs);
  }

  const float windThr = (maxWindKnots > 5.0f) ? maxWindKnots : 18.0f;
  if (cond.hasLiveWind && cond.windSpeedKnots >= windThr) {
    const bool crit = (cond.windSpeedKnots >= (windThr + 8.0f));
    seenThisPass[SGC_HIGH_WIND] = true;
    snprintf(detail, sizeof(detail), "Wind %.0fkt >= %.0fkt limit", cond.windSpeedKnots, windThr);
    raiseCondition(
        SGC_HIGH_WIND, crit ? SG_CRITICAL : SG_WARNING,
        crit ? "GALE WIND ALERT" : "STRONG WIND WARN",
        detail,
        crit ? "Return to shelter harbour" : "Watch lee shore & squalls",
        nowMs);
  }

  if (extra) {
    if (extra->officialLevel >= 2) {
      seenThisPass[SGC_OFFICIAL_WARN] = true;
      snprintf(detail, sizeof(detail), "%.47s", extra->officialText ? extra->officialText : "");
      raiseCondition(SGC_OFFICIAL_WARN, extra->officialLevel >= 3 ? SG_CRITICAL : SG_WARNING,
                     "OFFICIAL WARNING", detail, "Heed INCOIS / IMD bulletin", nowMs);
    }
    if (!extra->wxPresent) {
      seenThisPass[SGC_WX_NONE] = true;
      raiseCondition(SGC_WX_NONE, SG_WARNING, "NO WEATHER DATA", "", "Sync at harbour", nowMs);
    } else if (extra->wxStale) {
      seenThisPass[SGC_WX_STALE] = true;
      raiseCondition(SGC_WX_STALE, SG_WARNING, "WEATHER IS OLD", "", "Sync at harbour", nowMs);
    }
    const bool waveSoon = extra->waveSoonM >= waveThr && !(cond.hasLiveWave && cond.waveHeightM >= waveThr);
    const bool windSoon = extra->windSoonKt >= windThr && !(cond.hasLiveWind && cond.windSpeedKnots >= windThr);
    if (waveSoon || windSoon) {
      seenThisPass[SGC_SEA_BUILDING] = true;
      raiseCondition(SGC_SEA_BUILDING, SG_WARNING, "ROUGH SEA COMING", "Above your limit within 6 h", "Plan to return", nowMs);
    }
    if (extra->batteryPct >= 0 && extra->batteryPct < 20) {
      seenThisPass[SGC_LOW_BATTERY] = true;
      snprintf(detail, sizeof(detail), "%.0f%%", extra->batteryPct);
      raiseCondition(SGC_LOW_BATTERY, extra->batteryPct < 8 ? SG_CRITICAL : SG_WARNING, "BATTERY LOW", detail, "Charge or go home", nowMs);
    }
    if (extra->rockAheadM >= 0) {
      seenThisPass[SGC_ROCK_AHEAD] = true;
      raiseCondition(SGC_ROCK_AHEAD, SG_WARNING, "ROCK AHEAD", "", "Slow down, steer away", nowMs);
    }
    if (extra->landAheadM >= 0) {
      seenThisPass[SGC_LAND_AHEAD] = true;
      raiseCondition(SGC_LAND_AHEAD, SG_WARNING, "LAND AHEAD", "", "Slow down, steer away", nowMs);
    }
    // Several boundaries share one code, so whether it was seen comes with the boundary.
    auto limit = [&](uint8_t code, const LimitAlert& a, const char* title, const char* action) {
      if (!a.on) return;
      seenThisPass[code] = true;
      raiseCondition(code, a.severity, title, a.name ? a.name : "", action, nowMs);
      acked_[code] = a.seen;
      if (activeCount_) active_[activeCount_ - 1].acknowledged = a.seen;
    };
    limit(SGC_LIMIT_CROSSED, extra->crossed, "BOUNDARY CROSSED", "Check position, turn back");
    limit(SGC_MPA_ZONE, extra->zone, "PROTECTED AREA", "Check local fishing rules");
    limit(SGC_LIMIT_NEAR, extra->limitNear, "BOUNDARY NEAR", "Check position");
    limit(SGC_ZONE_NEAR, extra->zoneNear, "ZONE NEAR", "Check position");
    if (extra->limitUnsure) {
      seenThisPass[SGC_LIMIT_UNSURE] = true;
      raiseCondition(SGC_LIMIT_UNSURE, SG_WARNING, "BORDER UNCERTAIN", "GPS accuracy too low", "Keep away from the line", nowMs);
    }
    if (extra->limitNoData) {
      seenThisPass[SGC_LIMIT_DATA] = true;
      raiseCondition(SGC_LIMIT_DATA, SG_WARNING, "BOUNDARY DATA", "Missing here, or old", "Sync at harbour", nowMs);
    }
  } else if (cond.safetyStatus[0] != '\0' &&
      strcmp(cond.safetyStatus, "SAFE_CONFIRMED") != 0 &&
      strcmp(cond.safetyStatus, "NORMAL") != 0 &&
      strcmp(cond.safetyStatus, "NO_WARN_DATA") != 0 &&
      strcmp(cond.safetyStatus, "NO_ACTIVE_BULLETIN") != 0 &&
      strcmp(cond.safetyStatus, "UNAVAILABLE") != 0) {
    const bool crit = (strcmp(cond.safetyStatus, "SEVERE") == 0 ||
                       strcmp(cond.safetyStatus, "UNSAFE") == 0 ||
                       strcmp(cond.safetyStatus, "CYCLONE") == 0);
    seenThisPass[SGC_OFFICIAL_WARN] = true;
    snprintf(detail, sizeof(detail), "Status:%s Src:%.22s",
             cond.safetyStatus, cond.advisorySource);
    raiseCondition(
        SGC_OFFICIAL_WARN, crit ? SG_CRITICAL : SG_WARNING,
        "OFFICIAL ADVISORY",
        detail,
        "Heed INCOIS / IMD bulletin",
        nowMs);
  }

  // 5. Shore proximity & MPA checks (using GPS when valid)
  if (gps.valid) {
    lastCoastDistM_ = computeCoastDistanceMeters(gps.latitude, gps.longitude);
    if (!extra && lastCoastDistM_ < 300.0f) {
      const bool crit = (lastCoastDistM_ < 150.0f);
      seenThisPass[SGC_SHORE_PROX] = true;
      snprintf(detail, sizeof(detail), "%.0fm from coast polyline", lastCoastDistM_);
      raiseCondition(
          SGC_SHORE_PROX, crit ? SG_CRITICAL : SG_WARNING,
          crit ? "SHALLOW / SHORE!" : "NEAR SHORELINE",
          detail,
          "Steer seaward; no sounder",
          nowMs);
    }

    char mpaName[28];
    if (!extra && isInsideProtectedArea(gps.latitude, gps.longitude, mpaName, sizeof(mpaName))) {
      seenThisPass[SGC_MPA_ZONE] = true;
      snprintf(detail, sizeof(detail), "Inside %.26s", mpaName);
      raiseCondition(
          SGC_MPA_ZONE, SG_WARNING,
          "PROTECTED / REEF",
          detail,
          "Verify local fishing rules",
          nowMs);
    }
  } else {
    lastCoastDistM_ = -1.0f;
  }

  // 6. Active Target / Waypoint onshore safety check
  if (!extra && targetValid && (isPointEastOfCoast(targetLat, targetLon) || computeCoastDistanceMeters(targetLat, targetLon) < 150.0f)) {
    seenThisPass[SGC_TARGET_ON_SHORE] = true;
    raiseCondition(
        SGC_TARGET_ON_SHORE, SG_WARNING,
        "TARGET NEAR SHORE",
        "Target falls near/on coastline",
        "Inspect approach before crossing",
        nowMs);
  }

  // 7. Compass, SD & Sync operational notices
  if (extra ? !extra->compassOk : !compass.sensorReady) {
    seenThisPass[SGC_COMPASS_FAULT] = true;
    raiseCondition(
        SGC_COMPASS_FAULT, SG_WARNING,
        "COMPASS FAULT",
        "MLX90393 not responding on I2C",
        "Using GPS COG fallback only",
        nowMs);
  } else if (!compass.calibrated) {
    seenThisPass[SGC_COMPASS_FAULT] = true;
    raiseCondition(
        SGC_COMPASS_FAULT, SG_INFO,
        "COMPASS UNCALIB",
        "Factory bias active; cal needed",
        "Hold LOCK 1.5s to calibrate",
        nowMs);
  }

  if (!sdPresent && !extra) {
    seenThisPass[SGC_SD_ABSENT] = true;
    raiseCondition(
        SGC_SD_ABSENT, SG_INFO,
        "SD CARD ABSENT",
        "Embedded chart & NVS only",
        "Insert FAT32 microSD for logs",
        nowMs);
  }

  if (syncFailures > 0 || (!extra && cond.isStale && !bundle.fromSd && !bundle.fromWifi)) {
    seenThisPass[SGC_SYNC_STALE] = true;
    if (syncFailures > 0 && syncErr && syncErr[0] != '\0') {
      snprintf(detail, sizeof(detail), "Sync fail (%u): %.28s", syncFailures, syncErr);
    } else {
      snprintf(detail, sizeof(detail), "Using bundled fallback sea/PFZ");
    }
    raiseCondition(
        SGC_SYNC_STALE, SG_INFO,
        "OFFLINE / STALE DATA",
        detail,
        "Long-press PAGE in port to sync",
        nowMs);
  }

  // Clear inactive condition tracking so re-triggering logs a fresh event
  for (size_t c = 0; c < SGC_COUNT; ++c) {
    if (!seenThisPass[c]) {
      wasActive_[c] = false;
      prevSeverity_[c] = SG_INFO;
      acked_[c] = false;
    }
  }
}

const SafetyAlertRecord* SafetyGateManager::highestUnacked() const {
  const SafetyAlertRecord* best = nullptr;
  for (uint8_t i = 0; i < activeCount_; ++i) {
    if (!active_[i].acknowledged) {
      if (!best || active_[i].severity > best->severity) {
        best = &active_[i];
      }
    }
  }
  return best;
}

const SafetyAlertRecord* SafetyGateManager::highestActive() const {
  const SafetyAlertRecord* best = nullptr;
  for (uint8_t i = 0; i < activeCount_; ++i) {
    if (!best || active_[i].severity > best->severity) {
      best = &active_[i];
    }
  }
  return best;
}

uint8_t SafetyGateManager::unackedCount() const {
  uint8_t cnt = 0;
  for (uint8_t i = 0; i < activeCount_; ++i) {
    if (!active_[i].acknowledged) cnt++;
  }
  return cnt;
}

uint8_t SafetyGateManager::highestActiveSeverity() const {
  const SafetyAlertRecord* best = highestActive();
  return best ? best->severity : SG_INFO;
}

const SafetyAlertRecord* SafetyGateManager::activeAt(size_t idx) const {
  return (idx < activeCount_) ? &active_[idx] : nullptr;
}

const SafetyAlertRecord* SafetyGateManager::historyAt(size_t newestFirstIdx) const {
  if (newestFirstIdx >= historyCount_) return nullptr;
  const int raw = static_cast<int>(historyHead_) - 1 - static_cast<int>(newestFirstIdx);
  const size_t slot = static_cast<size_t>((raw + static_cast<int>(MAX_HISTORY) * 2) % MAX_HISTORY);
  return &history_[slot];
}

void SafetyGateManager::acknowledgeHighest() {
  const SafetyAlertRecord* top = highestUnacked();
  if (top) acknowledge(top->code);
}

void SafetyGateManager::acknowledge(uint8_t code) {
  if (code < SGC_COUNT) acked_[code] = true;
  for (uint8_t i = 0; i < activeCount_; ++i) {
    if (active_[i].code == code) {
      active_[i].acknowledged = true;
    }
  }
}

void SafetyGateManager::acknowledgeAll() {
  for (uint8_t i = 0; i < activeCount_; ++i) {
    if (active_[i].code < SGC_COUNT) {
      acked_[active_[i].code] = true;
    }
    active_[i].acknowledged = true;
  }
}
