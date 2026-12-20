#include "marine_features.h"
#include "nav_engine.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <SD.h>
#endif
// The PC simulator supplies its own Preferences, so saving and loading run the same code there.
#if defined(ARDUINO) || defined(MATSYA_SIM)
#include <Preferences.h>
#define MATSYA_HAS_PREFS 1
#endif

MarineFeaturesManager gMarineFeatures;

namespace {

static constexpr const char* NVS_MOB_NS = "matsya_mob";
static constexpr const char* NVS_WPT_NS = "matsya_wpt";
static constexpr const char* SD_WPT_PATH = "/waypoints.csv";
static constexpr const char* SD_TRK_DIR  = "/tracks";
static constexpr const char* SD_TRK_PATH = "/tracks/trip_latest.csv";

} // namespace

MarineFeaturesManager::MarineFeaturesManager()
    : activeWaypointIdx_(-1),
      trackHead_(0),
      trackCount_(0),
      lastTrackMs_(0),
      lastTrackLat_(0.0),
      lastTrackLon_(0.0),
      hasLastTrackPt_(false),
      unsavedSdTrackPts_(0),
      csvHeaderWritten_(false) {
  memset(&mob_, 0, sizeof(mob_));
  memset(&anchor_, 0, sizeof(anchor_));
  memset(waypoints_, 0, sizeof(waypoints_));
  memset(track_, 0, sizeof(track_));
  memset(&trip_, 0, sizeof(trip_));
}

void MarineFeaturesManager::begin(bool sdReady, float defaultAnchorRadiusM) {
  memset(&mob_, 0, sizeof(mob_));
  memset(&anchor_, 0, sizeof(anchor_));
  anchor_.radiusM = (defaultAnchorRadiusM >= 15.0f) ? defaultAnchorRadiusM : 50.0f;
  memset(waypoints_, 0, sizeof(waypoints_));
  activeWaypointIdx_ = -1;
  memset(track_, 0, sizeof(track_));
  trackHead_ = 0;
  trackCount_ = 0;
  lastTrackMs_ = 0;
  hasLastTrackPt_ = false;
  unsavedSdTrackPts_ = 0;
  memset(&trip_, 0, sizeof(trip_));
  trip_.tracking = true;
  csvHeaderWritten_ = false;

  loadMobFromNvs();
  loadWaypointsFromNvs();
  (void)sdReady;
}

void MarineFeaturesManager::update(const GpsFix& gps, bool sdReady, uint32_t nowMs) {
  // 1. Update active MOB range & bearing continuously
  if (mob_.active && mob_.posKnown && gps.valid) {
    mob_.distMeters = NavMath::haversineDistanceMeters(gps.latitude, gps.longitude, mob_.lat, mob_.lon);
    mob_.bearingDeg = NavMath::computeTrueBearingDeg(gps.latitude, gps.longitude, mob_.lat, mob_.lon);
  }

  // 2. Anchor Watch drag monitor (HDOP-aware margin prevents false GPS jitter alarms)
  if (anchor_.active && gps.valid) {
    anchor_.currentDistM = NavMath::haversineDistanceMeters(
        gps.latitude, gps.longitude, anchor_.anchorLat, anchor_.anchorLon);
    if (anchor_.currentDistM > anchor_.maxDriftM) {
      anchor_.maxDriftM = anchor_.currentDistM;
    }
    const float rawMargin = gps.hdop * 2.5f;
    anchor_.hdopMarginM = (rawMargin < 4.0f) ? 4.0f : ((rawMargin > 25.0f) ? 25.0f : rawMargin);
    anchor_.dragging = (anchor_.currentDistM > (anchor_.radiusM + anchor_.hdopMarginM));
  } else if (!anchor_.active) {
    anchor_.dragging = false;
  }

  // 3. Trip Computer update (1-second cadence)
  if (trip_.tracking && (trip_.lastTickMs == 0 || (nowMs - trip_.lastTickMs) >= 1000UL)) {
    const uint32_t dtSec = (trip_.lastTickMs == 0) ? 1UL : ((nowMs - trip_.lastTickMs) / 1000UL);
    trip_.lastTickMs = nowMs;
    trip_.totalSec += dtSec;
    if (gps.valid) {
      if (gps.sogKnots >= 0.4f) {
        trip_.movingSec += dtSec;
      }
      if (gps.sogKnots > trip_.maxSogKnots && !gps.hdopDegraded && !gps.positionJump) {
        trip_.maxSogKnots = gps.sogKnots;
      }
      if (trip_.hasLastFix) {
        // Measure from the last counted point, so slow movement adds up instead of being
        // dropped every second. 8 m is above GPS jitter at rest. A jump faster than 40 kt is ignored.
        const double stepM = NavMath::haversineDistanceMeters(trip_.lastLat, trip_.lastLon, gps.latitude, gps.longitude);
        const double dt = (nowMs - trip_.lastStepMs) / 1000.0;
        if (stepM >= 8.0) {
          if (gps.sogKnots >= 0.4f && stepM <= 20.6 * (dt > 1.0 ? dt : 1.0)) {
            trip_.distanceMeters += stepM;
          }
          trip_.lastLat = gps.latitude;
          trip_.lastLon = gps.longitude;
          trip_.lastStepMs = nowMs;
        }
      } else {
        trip_.lastLat = gps.latitude;
        trip_.lastLon = gps.longitude;
        trip_.lastStepMs = nowMs;
        trip_.hasLastFix = true;
      }

      if (trip_.movingSec > 0) {
        const double avgMs = trip_.distanceMeters / static_cast<double>(trip_.movingSec);
        trip_.avgSogKnots = static_cast<float>(avgMs * 1.94384449);
      }
    }
  }

  // 4. Track Recorder (compact 256-pt ring buffer + periodic SD CSV append)
  if (gps.valid) {
    bool shouldLog = false;
    if (!hasLastTrackPt_) {
      shouldLog = true;
    } else {
      const double stepM = NavMath::haversineDistanceMeters(lastTrackLat_, lastTrackLon_, gps.latitude, gps.longitude);
      if (stepM >= 25.0 || ((nowMs - lastTrackMs_) >= 30000UL && gps.sogKnots >= 0.4f)) {
        shouldLog = true;
      }
    }

    if (shouldLog) {
      TrackPoint pt;
      pt.lat = static_cast<float>(gps.latitude);
      pt.lon = static_cast<float>(gps.longitude);
      const long sogT = lroundf(gps.sogKnots * 10.0f);
      pt.sogTenths = (sogT > 0) ? static_cast<uint16_t>(sogT) : 0;
      pt.tsSec = nowMs / 1000UL;

      track_[trackHead_] = pt;
      trackHead_ = (trackHead_ + 1) % MAX_TRACK_POINTS;
      if (trackCount_ < MAX_TRACK_POINTS) trackCount_++;

      lastTrackLat_ = gps.latitude;
      lastTrackLon_ = gps.longitude;
      lastTrackMs_ = nowMs;
      hasLastTrackPt_ = true;
      unsavedSdTrackPts_++;

      if (sdReady && unsavedSdTrackPts_ >= 4) {
        flushTrackCsv(true, unsavedSdTrackPts_);
        unsavedSdTrackPts_ = 0;
      }
    }
  }
}

bool MarineFeaturesManager::triggerMob(const GpsFix& gps, uint32_t nowMs) {
  if (mob_.active) return true;  // a second press must never move the saved position
  mob_.active = true;
  mob_.posKnown = gps.valid || hasLastTrackPt_;
  mob_.posWasOld = !gps.valid && hasLastTrackPt_;
  if (gps.valid) {
    mob_.lat = gps.latitude;
    mob_.lon = gps.longitude;
  } else if (hasLastTrackPt_) {
    mob_.lat = lastTrackLat_;
    mob_.lon = lastTrackLon_;
  } else {
    mob_.lat = gps.latitude;
    mob_.lon = gps.longitude;
  }
  mob_.markedAtMs = nowMs;
  mob_.utcHour = gps.utcHour;
  mob_.utcMin = gps.utcMinute;
  if (mob_.posKnown) {
    mob_.distMeters = NavMath::haversineDistanceMeters(gps.latitude, gps.longitude, mob_.lat, mob_.lon);
    mob_.bearingDeg = NavMath::computeTrueBearingDeg(gps.latitude, gps.longitude, mob_.lat, mob_.lon);
  }
  saveMobToNvs();
  return true;
}

void MarineFeaturesManager::clearMob() {
  memset(&mob_, 0, sizeof(mob_));
  saveMobToNvs();
}

bool MarineFeaturesManager::startAnchorWatch(const GpsFix& gps, float radiusM, uint32_t nowMs) {
  if (!gps.valid) return false;
  anchor_.active = true;
  anchor_.dragging = false;
  anchor_.anchorLat = gps.latitude;
  anchor_.anchorLon = gps.longitude;
  anchor_.radiusM = (radiusM >= 15.0f) ? ((radiusM <= 500.0f) ? radiusM : 500.0f) : 50.0f;
  anchor_.currentDistM = 0.0f;
  anchor_.maxDriftM = 0.0f;
  const float rawMargin = gps.hdop * 2.5f;
  anchor_.hdopMarginM = (rawMargin < 4.0f) ? 4.0f : ((rawMargin > 25.0f) ? 25.0f : rawMargin);
  anchor_.startedAtMs = nowMs;
  return true;
}

void MarineFeaturesManager::stopAnchorWatch() {
  anchor_.active = false;
  anchor_.dragging = false;
  anchor_.currentDistM = 0.0f;
}

void MarineFeaturesManager::adjustAnchorRadius(float deltaM) {
  float nr = anchor_.radiusM + deltaM;
  if (nr < 15.0f) nr = 15.0f;
  if (nr > 500.0f) nr = 500.0f;
  anchor_.radiusM = nr;
}

int8_t MarineFeaturesManager::addWaypointAtBoat(const GpsFix& gps, const char* prefix, bool sdReady) {
  const int8_t slot = addWaypoint(gps.latitude, gps.longitude, gps.valid ? 0 : 1, prefix, sdReady);
  if (slot >= 0) {
    activeWaypointIdx_ = slot;
    saveWaypointsToNvs();
  }
  return slot;
}

void MarineFeaturesManager::restoreTrip(const TripStats& t) {
  trip_ = t;
  trip_.hasLastFix = false;
  trip_.lastTickMs = 0;
  trip_.lastStepMs = 0;
  trip_.tracking = true;
}

void MarineFeaturesManager::restoreTrackPoint(const TrackPoint& p) {
  track_[trackHead_] = p;
  trackHead_ = (trackHead_ + 1) % MAX_TRACK_POINTS;
  if (trackCount_ < MAX_TRACK_POINTS) trackCount_++;
}

int8_t MarineFeaturesManager::addWaypoint(double lat, double lon, uint8_t kind, const char* prefix, bool sdReady) {
  int8_t slot = -1;
  for (size_t i = 0; i < MAX_WAYPOINTS; ++i) {
    if (!waypoints_[i].used) {
      slot = static_cast<int8_t>(i);
      break;
    }
  }
  if (slot < 0) return -1;

  WaypointSlot& wp = waypoints_[slot];
  memset(&wp, 0, sizeof(wp));
  wp.used = true;
  wp.lat = lat;
  wp.lon = lon;
  wp.kind = kind;
  snprintf(wp.name, sizeof(wp.name), "%s%02d", (prefix && prefix[0]) ? prefix : "WPT", slot + 1);

  saveWaypointsToNvs();
  exportWaypointsToSd(sdReady);
  return slot;
}

bool MarineFeaturesManager::deleteWaypoint(uint8_t idx, bool sdReady) {
  if (idx >= MAX_WAYPOINTS || !waypoints_[idx].used) return false;
  memset(&waypoints_[idx], 0, sizeof(waypoints_[idx]));
  if (activeWaypointIdx_ == static_cast<int8_t>(idx)) {
    activeWaypointIdx_ = -1;
  }
  saveWaypointsToNvs();
  exportWaypointsToSd(sdReady);
  return true;
}

void MarineFeaturesManager::selectWaypoint(int8_t idx) {
  if (idx < 0 || idx >= static_cast<int8_t>(MAX_WAYPOINTS) || !waypoints_[idx].used) {
    activeWaypointIdx_ = -1;
  } else {
    activeWaypointIdx_ = idx;
  }
}

const WaypointSlot* MarineFeaturesManager::activeWaypoint() const {
  if (activeWaypointIdx_ < 0 || activeWaypointIdx_ >= static_cast<int8_t>(MAX_WAYPOINTS)) return nullptr;
  return waypoints_[activeWaypointIdx_].used ? &waypoints_[activeWaypointIdx_] : nullptr;
}

const WaypointSlot* MarineFeaturesManager::waypointAt(uint8_t idx) const {
  if (idx >= MAX_WAYPOINTS || !waypoints_[idx].used) return nullptr;
  return &waypoints_[idx];
}

uint8_t MarineFeaturesManager::usedWaypointCount() const {
  uint8_t cnt = 0;
  for (size_t i = 0; i < MAX_WAYPOINTS; ++i) {
    if (waypoints_[i].used) cnt++;
  }
  return cnt;
}

const TrackPoint* MarineFeaturesManager::trackAt(size_t oldestFirstIdx) const {
  if (oldestFirstIdx >= trackCount_) return nullptr;
  const size_t start = (trackCount_ == MAX_TRACK_POINTS) ? trackHead_ : 0;
  return &track_[(start + oldestFirstIdx) % MAX_TRACK_POINTS];
}

void MarineFeaturesManager::clearTrackAndTrip(bool sdReady) {
  memset(track_, 0, sizeof(track_));
  trackHead_ = 0;
  trackCount_ = 0;
  hasLastTrackPt_ = false;
  unsavedSdTrackPts_ = 0;
  memset(&trip_, 0, sizeof(trip_));
  trip_.tracking = true;

#ifdef ARDUINO
  if (sdReady) {
    SpiBusGuard guard(SPI_DEV_SD);
    if (SD.exists(SD_TRK_PATH)) SD.remove(SD_TRK_PATH);
  }
#else
  (void)sdReady;
#endif
  csvHeaderWritten_ = false;
}

void MarineFeaturesManager::saveMobToNvs() {
#ifdef MATSYA_HAS_PREFS
  Preferences prefs;
  if (!prefs.begin(NVS_MOB_NS, false)) return;
  prefs.putBool("active", mob_.active);
  prefs.putDouble("lat", mob_.lat);
  prefs.putDouble("lon", mob_.lon);
  prefs.putUChar("uHr", mob_.utcHour);
  prefs.putUChar("uMin", mob_.utcMin);
  prefs.putBool("pos", mob_.posKnown);
  prefs.putBool("old", mob_.posWasOld);
  prefs.end();
#endif
}

void MarineFeaturesManager::loadMobFromNvs() {
#ifdef MATSYA_HAS_PREFS
  Preferences prefs;
  if (!prefs.begin(NVS_MOB_NS, true)) return;
  mob_.active = prefs.getBool("active", false);
  mob_.lat = prefs.getDouble("lat", 0.0);
  mob_.lon = prefs.getDouble("lon", 0.0);
  mob_.utcHour = prefs.getUChar("uHr", 0);
  mob_.utcMin = prefs.getUChar("uMin", 0);
  mob_.posKnown = prefs.getBool("pos", true);
  mob_.posWasOld = prefs.getBool("old", false);
  prefs.end();
  if (mob_.active && (mob_.lat < -90.0 || mob_.lat > 90.0 || mob_.lon < -180.0 || mob_.lon > 180.0)) {
    mob_.active = false;
  }
#endif
}

void MarineFeaturesManager::saveWaypointsToNvs() {
#ifdef MATSYA_HAS_PREFS
  Preferences prefs;
  if (!prefs.begin(NVS_WPT_NS, false)) return;
  prefs.putBytes("slots", waypoints_, sizeof(waypoints_));
  prefs.putChar("actIdx", activeWaypointIdx_);
  prefs.end();
#endif
}

void MarineFeaturesManager::loadWaypointsFromNvs() {
#ifdef MATSYA_HAS_PREFS
  Preferences prefs;
  if (!prefs.begin(NVS_WPT_NS, true)) return;
  const size_t got = prefs.getBytesLength("slots");
  if (got == sizeof(waypoints_)) {
    prefs.getBytes("slots", waypoints_, sizeof(waypoints_));
  }
  activeWaypointIdx_ = prefs.getChar("actIdx", -1);
  if (activeWaypointIdx_ >= static_cast<int8_t>(MAX_WAYPOINTS) ||
      (activeWaypointIdx_ >= 0 && !waypoints_[activeWaypointIdx_].used)) {
    activeWaypointIdx_ = -1;
  }
  prefs.end();
#endif
}

void MarineFeaturesManager::exportWaypointsToSd(bool sdReady) {
#ifdef ARDUINO
  if (!sdReady) return;
  SpiBusGuard guard(SPI_DEV_SD);
  File f = SD.open(SD_WPT_PATH, FILE_WRITE);
  if (!f) return;
  f.println("slot,name,lat,lon,kind");
  for (size_t i = 0; i < MAX_WAYPOINTS; ++i) {
    if (!waypoints_[i].used) continue;
    f.printf("%u,%s,%.6f,%.6f,%u\n",
             static_cast<unsigned>(i),
             waypoints_[i].name,
             waypoints_[i].lat,
             waypoints_[i].lon,
             static_cast<unsigned>(waypoints_[i].kind));
  }
  f.close();
#else
  (void)sdReady;
#endif
}

void MarineFeaturesManager::flushTrackCsv(bool sdReady, size_t recentCount) {
#ifdef ARDUINO
  if (!sdReady || trackCount_ == 0 || recentCount == 0) return;
  if (recentCount > trackCount_) recentCount = trackCount_;
  SpiBusGuard guard(SPI_DEV_SD);
  if (!SD.exists(SD_TRK_DIR)) {
    SD.mkdir(SD_TRK_DIR);
  }
  const bool needHeader = !csvHeaderWritten_ || !SD.exists(SD_TRK_PATH);
  File f = SD.open(SD_TRK_PATH, FILE_APPEND);
  if (!f) return;
  if (needHeader) {
    f.println("ts_sec,lat,lon,sog_kt");
    csvHeaderWritten_ = true;
  }
  const size_t start = trackCount_ - recentCount;
  for (size_t i = start; i < trackCount_; ++i) {
    const TrackPoint* pt = trackAt(i);
    if (!pt) continue;
    f.printf("%lu,%.6f,%.6f,%.1f\n",
             static_cast<unsigned long>(pt->tsSec),
             pt->lat,
             pt->lon,
             static_cast<float>(pt->sogTenths) / 10.0f);
  }
  f.close();
#else
  (void)sdReady;
  (void)recentCount;
#endif
}
