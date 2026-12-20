#pragma once

#include <stdint.h>
#include "config.h"

struct MarineSettings {
  // Display & Units
  uint8_t  theme;          // day, night, red; plotter only: 3 = day and night by the sun
  bool     unitsNm;
  bool     speedKmh;
  float    magDeclinationDeg;

  // Map Layers (8 configurable layers)
  bool     showGrid;
  bool     showPfz;
  bool     showLanding;
  bool     showBathy;
  bool     showMpa;
  bool     showTrack;
  bool     showWaypoints;
  bool     showBoat;

  // Sync & Safety Thresholds
  bool     autoSyncEnabled;
  uint16_t syncRetryMin;
  float    maxWaveM;
  float    maxWindKnots;
  float    minCoastWarnKm;
  float    maxHdopWarn;
  uint16_t gpsStaleSec;
  float    anchorRadiusM;

  // Plotter
  bool     marathi;
  bool     tempF;
  bool     pressMbar;
  uint8_t  depthUnit;   // 0 m, 1 ft, 2 fathoms
  uint8_t  homeIdx;     // kLandingCentres index, when homeKind is 1
  uint8_t  homeKind;    // 0 not set, 1 a harbour, 2 the position below
  double   homeLat, homeLon;
  bool     showLimits;  // maritime boundaries on the chart; they are watched either way
  bool     showSoundings;
  bool     showHazards;

  // Fishing spots on the chart (showPfz is the master switch)
  uint8_t  spotMask;     // bit 0 low, 1 medium, 2 high, 3 INCOIS zones, 4 other places the server names
  bool     spotNames;
  bool     spotScores;
  bool     spotGrid;     // the squares the predictions speak for
  bool     spotByScore;  // order for Up / Down: best score first instead of nearest first

  // Credentials (stored cleanly in NVS rather than hardcoded in source)
  char     wifiSsid[33];
  char     wifiPass[65];
  char     syncUrl[96];

  MarineSettings();
  void resetDefaults();
};

class SettingsStore {
public:
  static bool load(MarineSettings& out);
  static bool save(const MarineSettings& in);
};
