#pragma once

#include <stdint.h>
#include <stddef.h>
#include "config.h"

static constexpr size_t MAX_WAYPOINTS    = 16;
static constexpr size_t MAX_TRACK_POINTS = 256;

struct MobState {
  bool     active;
  double   lat;
  double   lon;
  uint32_t markedAtMs;
  uint8_t  utcHour;
  uint8_t  utcMin;
  float    distMeters;
  float    bearingDeg;
  bool     posKnown;     // false: no position was available, lat/lon are meaningless
  bool     posWasOld;    // saved from the last known position, not a live fix
};

struct AnchorWatchState {
  bool     active;
  bool     dragging;
  double   anchorLat;
  double   anchorLon;
  float    radiusM;
  float    currentDistM;
  float    maxDriftM;
  float    hdopMarginM;
  uint32_t startedAtMs;
};

struct WaypointSlot {
  bool    used;
  char    name[16];
  double  lat;
  double  lon;
  uint8_t kind; // 0=Boat mark, 1=PFZ save, 2=Harbour
};

struct TrackPoint {
  float    lat;
  float    lon;
  uint16_t sogTenths;
  uint32_t tsSec;
};

struct TripStats {
  bool     tracking;
  uint32_t movingSec;
  uint32_t totalSec;
  double   distanceMeters;
  float    maxSogKnots;
  float    avgSogKnots;
  double   lastLat;
  double   lastLon;
  bool     hasLastFix;
  uint32_t lastTickMs;
  uint32_t lastStepMs;   // when lastLat/lastLon was taken
  uint32_t startEpoch;   // UTC, 0 until the clock is known
};

class MarineFeaturesManager {
public:
  MarineFeaturesManager();

  void begin(bool sdReady, float defaultAnchorRadiusM);
  void update(const GpsFix& gps, bool sdReady, uint32_t nowMs);

  // MOB (Man Overboard)
  bool triggerMob(const GpsFix& gps, uint32_t nowMs);
  void clearMob();
  const MobState& mob() const { return mob_; }

  // Anchor Watch
  bool startAnchorWatch(const GpsFix& gps, float radiusM, uint32_t nowMs);
  void stopAnchorWatch();
  void adjustAnchorRadius(float deltaM);
  const AnchorWatchState& anchor() const { return anchor_; }

  // 16-slot Waypoint Manager
  int8_t addWaypoint(double lat, double lon, uint8_t kind, const char* prefix, bool sdReady);
  int8_t addWaypointAtBoat(const GpsFix& gps, const char* prefix, bool sdReady);
  bool   deleteWaypoint(uint8_t idx, bool sdReady);
  void   selectWaypoint(int8_t idx);
  int8_t activeWaypointIndex() const { return activeWaypointIdx_; }
  const WaypointSlot* activeWaypoint() const;
  const WaypointSlot* waypointAt(uint8_t idx) const;
  uint8_t usedWaypointCount() const;

  // 256-point Track Recorder + SD CSV
  size_t trackCount() const { return trackCount_; }
  const TrackPoint* trackAt(size_t oldestFirstIdx) const;
  void clearTrackAndTrip(bool sdReady);

  // Trip Computer
  const TripStats& trip() const { return trip_; }
  void pauseTrip(bool paused) { trip_.tracking = !paused; }
  void setTripStart(uint32_t epoch) { if (!trip_.startEpoch) trip_.startEpoch = epoch; }
  // Power-cut recovery: continue an earlier trip and its track. Timers restart from now.
  void restoreTrip(const TripStats& t);
  void restoreTrackPoint(const TrackPoint& p);

private:
  MobState         mob_;
  AnchorWatchState anchor_;
  WaypointSlot     waypoints_[MAX_WAYPOINTS];
  int8_t           activeWaypointIdx_;

  TrackPoint       track_[MAX_TRACK_POINTS];
  size_t           trackHead_;
  size_t           trackCount_;
  uint32_t         lastTrackMs_;
  double           lastTrackLat_;
  double           lastTrackLon_;
  bool             hasLastTrackPt_;
  uint8_t          unsavedSdTrackPts_;

  TripStats        trip_;
  bool             csvHeaderWritten_;

  void saveMobToNvs();
  void loadMobFromNvs();
  void saveWaypointsToNvs();
  void loadWaypointsFromNvs();
  void exportWaypointsToSd(bool sdReady);
  void flushTrackCsv(bool sdReady, size_t recentCount);
};

extern MarineFeaturesManager gMarineFeatures;
