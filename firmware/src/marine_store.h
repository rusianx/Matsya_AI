#pragma once

#include <stdint.h>
#include <stddef.h>
#include "phase4_grid_data.h"
#include "config.h"

#ifdef ARDUINO
#include <TFT_eSPI.h>
#endif

static constexpr size_t MAX_RUNTIME_CELLS = 128; // 97 SpatioOcean 0.25 deg cells today, with room for more
static constexpr size_t MAX_RUNTIME_PFZ   = 128; // the INCOIS Maharashtra advisory has about 110 points

static constexpr uint8_t HAB_UNKNOWN = 255; // habPct when the prediction batch carries no habitat score

static constexpr uint16_t CHL_UNKNOWN = 65535;

struct RuntimePhase4Cell {
  float    lat;
  float    lon;
  uint16_t probTenths;       // e.g. 282 = 28.2%
  uint8_t  habPct;           // 0..100
  uint8_t  tier;             // 3=High, 2=Moderate, 1=Low, 0=Trace
  uint16_t distKmX10;        // Distance to coast * 10
  uint8_t  consistencyYears; // 0..5 years (0 = unavailable unless synced from backend)
  uint16_t chlX100;          // satellite chlorophyll-a, mg/m3 x 100, or CHL_UNKNOWN
};

struct RuntimePfzPoint {
  char  name[26];
  float lat;
  float lon;
};

enum FishingFilterMode : uint8_t {
  MFILT_ALL      = 0,
  MFILT_HIGH     = 1,
  MFILT_5KM      = 2,
  MFILT_10KM     = 3,
  MFILT_25KM     = 4,
  MFILT_BEST_HAB = 5,
  MFILT_CLOSEST  = 6,
  MFILT_COUNT    = 7
};

struct FishingRecommendation {
  uint8_t cellIdx;
  float   distKm;
  char    reason[44];
  bool    valid;
};

class MarineRuntimeStore {
public:
  uint8_t           cellCount;
  RuntimePhase4Cell cells[MAX_RUNTIME_CELLS];

  SpotMeta          meta;

  uint8_t           pfzCount;
  RuntimePfzPoint   pfzPoints[MAX_RUNTIME_PFZ];

  uint8_t           namedCount;
  RuntimeNamedSpot  named[MAX_NAMED_SPOTS];
#if MATSYA_USE_PLOTTER
  SeaConditions     conditions;  // of the last package, kept with it in flash
#endif

  MarineRuntimeStore();

  void    initFromEmbeddedFallback();
  uint8_t highCellCount() const;
  size_t  findNearestCell(double lat, double lon) const;
  size_t  findNearestLandingCentre(double lat, double lon, float& outDistM, float& outBearingDeg) const;

  uint8_t buildFilteredList(uint8_t filterMode, double boatLat, double boatLon, uint8_t* outIdx, uint8_t maxOut) const;
  FishingRecommendation recommendBestZone(double boatLat, double boatLon) const;
  static const char* filterLabel(uint8_t filterMode);

#ifdef ARDUINO
  // Streams optional pre-rendered /tiles/maha_z<zoom>.rgb565 from SD row-by-row
  // inside the active strip without allocating a full-screen framebuffer.
  // Returns false cleanly when SD or tile is absent so vector chart renders instead.
  bool tryDrawSdBasemapTile(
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
      bool sdReady);
#endif
};

extern MarineRuntimeStore gMarineStore;
