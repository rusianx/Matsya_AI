#pragma once
/**
 * MatsyaAI — Frontend-Aligned Portrait Marine UI (240x320, ST7789)
 *
 * Mirrors the exact visual language and map predictions of the MatsyaAI web
 * frontend (`frontend/src/index.css`, `Overview.tsx`, `MarineMap.tsx`):
 *   - Clean minimal light theme (#f6f7f9 / #ffffff / #0b1f33 / #0b6bcb)
 *   - At-Sea dark marine mode + Night-Watch red mode
 *   - All 97 Phase 4 SpatioOcean 0.25 deg grid cells (#1d5fb4 / #5b9be0 / #a9cdf2)
 *   - Official INCOIS PFZ markers (#0f8a66), 9 Maharashtra landing centres (#0b1f33),
 *     GEBCO bathymetry contours (10/20/50/100m), and Malvan MPA (#9333ea)
 *   - Double-strip 240x160 TFT_eSprite rendering guarded by SpiBusGuard(SPI_DEV_TFT)
 */

#include <stdint.h>
#include "config.h"

#ifdef ARDUINO
#include <Arduino.h>
#include <TFT_eSPI.h>
#endif

static constexpr int16_t MATSYA_TFT_W   = 240;
static constexpr int16_t MATSYA_TFT_H   = 320;
static constexpr int16_t MATSYA_STRIP_H = 160;

enum MatsyaTheme : uint8_t {
  MATSYA_THEME_LIGHT = 0, // MatsyaAI Frontend Daylight: #f6f7f9 bg, #ffffff card, #0b1f33 ink, #0b6bcb blue
  MATSYA_THEME_DARK  = 1, // At-Sea Dark Marine: #0b1524 bg, #132238 card, #38bdf8 sky highlight
  MATSYA_THEME_RED   = 2  // Night-Watch Red: #000000 bg, #1e0000 card, #ff3b3b night-vision ink
};

enum MatsyaScreen : uint8_t {
  MSCR_HOME           = 0, // MatsyaAI Animated Hero Homepage (matches frontend/src/pages/HomePage.tsx)
  MSCR_APP_GRID       = 1, // Garmin Marine Pro 3x3 Quick App Launcher Grid (2-click access)
  MSCR_OVERVIEW       = 2, // Frontend Overview (Safety badge, 2x2 KPIs, District wave list)
  MSCR_MARINE_CHART   = 3, // Frontend MarineMap (Top Weather Strip + 97 Phase 4 cells + PFZ + GEBCO + MPA)
  MSCR_HOTSPOTS       = 4, // Frontend FishingZones (Ranked Phase 4 high-activity cells & CellDetail)
  MSCR_COMPASS_NAV    = 5, // Frontend At-Sea HUD & CompassRose (drift-compensated steering)
  MSCR_SEA_CONDITIONS = 6, // Frontend Weather & Safety Conditions (2x3 Garmin Instrument Gauges)
  MSCR_HARBOUR_SYNC   = 7, // Frontend FreshnessHUD + ESP32 Harbour Wi-Fi & NVS Sync
  MSCR_COMPASS_CAL    = 8, // MLX90393 I2C Figure-8 Calibration
  MSCR_DISPLAY_SYS    = 9, // Map Layer Toggles + Theme + Units + ESP32 Telemetry
  MSCR_COUNT          = 10
};

enum MatsyaUiAlert : uint8_t {
  MALERT_NONE       = 0x00,
  MALERT_NO_GPS     = 0x01,
  MALERT_NO_SD      = 0x02,
  MALERT_NO_COMPASS = 0x04,
  MALERT_NO_WIFI    = 0x08,
  MALERT_BAD_BUNDLE = 0x10
};

enum MatsyaUiKey : uint8_t {
  MKEY_PREV         = 0, // GPIO 32: Previous item / Previous Phase 4 cell / Up
  MKEY_NEXT         = 1, // GPIO 33: Next item / Next Phase 4 cell / Down
  MKEY_LOCK         = 2, // GPIO 25: Lock target / Toggle layer or option / Confirm
  MKEY_PAGE         = 3, // GPIO 26 short: Cycle primary views / Overview
  MKEY_DOUBLE_THEME = 4, // GPIO 26 double: Cycle DAY -> NIGHT -> RED
  MKEY_LONG_SYNC    = 5, // GPIO 26 >=3.0s: Open Harbour Wi-Fi Sync
  MKEY_LONG_CAL     = 6, // GPIO 25 >=2.5s: Open Compass Calibration
  MKEY_LONG_PREV    = 7, // GPIO 32 >=0.9s: Context action (Center on Boat / Prev filter)
  MKEY_LONG_NEXT    = 8  // GPIO 33 >=0.9s: Context action (Pan mode / Next filter)
};

enum MatsyaToastSeverity : uint8_t {
  MTOAST_INFO = 0,
  MTOAST_WARN = 1,
  MTOAST_CRIT = 2
};

struct MatsyaToast {
  bool     active;
  uint8_t  severity;
  char     title[24];
  char     body[44];
  uint32_t expiresMs;
};

enum MatsyaOverlay : uint8_t {
  MOVL_NONE         = 0,
  MOVL_SAFETY       = 1,
  MOVL_MOB          = 2,
  MOVL_ANCHOR       = 3,
  MOVL_MARINE_TOOLS = 4,
  MOVL_DIAGNOSTICS  = 5
};

struct MatsyaUiState {
  MatsyaScreen screen;
  MatsyaTheme  theme;
  uint8_t      alerts;          // Live sensor/device alerts (never overwritten by fault preview)
  uint8_t      faultPreviewMask;// Non-destructive QA preview bitmask
  uint8_t      appGridCursor;  // Selected tile (0..8) in 3x3 Garmin App Grid Launcher
  uint8_t      selectedCellIdx; // Selected cell inside runtime 97 cells (0 = top 28.2%)
  uint8_t      selectedSpotIdx; // Active index in runtime MarineBundle.spots
  uint8_t      filterMode;      // FishingFilterMode for Fishing Zones list
  uint8_t      filteredCursor;  // Cursor inside filtered list
  bool         targetLocked;    // Locked waypoint navigation active
  uint8_t      sysCursor;       // Active cursor inside Layers & System screen
  uint8_t      chartZoomIdx;    // 0=Full Coast (15.3..20.3N), 1=Regional, 2=Focused
  bool         panMode;         // Chart manual panning mode
  float        panLatOffset;
  float        panLonOffset;
  bool         unitsNm;         // false = km, true = nm
  bool         speedKmh;        // false = knots, true = km/h
  bool         sdPresent;
  bool         settingsDirty;   // Signals main loop to persist updated settings in NVS
  float        cfgMaxWaveM;     // Configurable safety threshold (from MarineSettings)
  float        cfgMaxWindKnots; // Configurable safety threshold (from MarineSettings)

  // Button visual feedback highlight (bit 0=PREV, 1=NEXT, 2=LOCK, 3=PAGE)
  uint8_t      activeBtnMask;
  uint32_t     activeBtnUntilMs;

  // Map layer switches (all 8 layers)
  bool         showGrid;
  bool         showPfz;
  bool         showLanding;
  bool         showBathy;
  bool         showMpa;
  bool         showTrack;
  bool         showWaypoints;
  bool         showBoat;

  // Overlay & Sub-Menu state (SafetyGate, MOB, Anchor, Tools, Diagnostics)
  uint8_t      activeOverlay;
  uint8_t      overlayCursor;
  uint8_t      toolsTab;

  // Settings / Diagnostics mirrors populated by main loop
  float        cfgMagDeclDeg;
  bool         cfgAutoSync;
  uint32_t     diagGpsChars;
  uint16_t     diagSyncOkCount;
  uint8_t      diagSyncFailCount;
  bool         diagWifiActive;
  char         diagLastSyncErr[32];
};

struct MatsyaPalette {
  uint16_t bg;           // Canvas / app background (#f6f7f9)
  uint16_t surface;      // Card surface (#ffffff)
  uint16_t surfaceMuted; // Sunken card header (#f2f4f7)
  uint16_t topbar;       // Top navigation bar
  uint16_t border;       // Card border (#e4e7ec)
  uint16_t text;         // Deep navy ink (#0b1f33)
  uint16_t muted;        // Secondary text (#475467)
  uint16_t primary;      // Brand ocean blue (#0b6bcb)
  uint16_t primaryBg;    // Subtle primary fill (#eef5fc)
  uint16_t success;      // Safety/PFZ green (#067647)
  uint16_t successBg;    // Subtle success fill (#ecfdf3)
  uint16_t warn;         // Caution amber (#b54708)
  uint16_t danger;       // Alert red (#b42318)
  uint16_t ocean;        // Sea basemap tint
  uint16_t land;         // Coastal land polygon tint
  uint16_t coast;        // Coastline stroke
  uint16_t gridHigh;     // Phase 4 tier 3 (#1d5fb4)
  uint16_t gridMod;      // Phase 4 tier 2 (#5b9be0)
  uint16_t gridLow;      // Phase 4 tier 1 (#a9cdf2)
  uint16_t gridEmpty;    // Phase 4 grid stroke (#c5d3e2)
  uint16_t pfzDot;       // INCOIS PFZ marker (#0f8a66)
  uint16_t mpaPurple;    // Malvan MPA (#9333ea)
};

#ifdef ARDUINO
class MatsyaChartplotterUI {
public:
  explicit MatsyaChartplotterUI(TFT_eSPI& tft);

  void begin(MatsyaTheme initialTheme = MATSYA_THEME_LIGHT);
  void render(const MatsyaUiState& st,
              const MarineBundle& bundle,
              const GpsFix& gps,
              const CompassState& compass,
              const NavSolution& nav,
              const SyncProgress& sync);

  void showToast(const char* title, const char* body, uint8_t severity = MTOAST_INFO, uint32_t durationMs = 2600UL);
  void clearToast();

  static MatsyaUiState makeDefaultState();
  static void handleKey(MatsyaUiState& st, MatsyaUiKey key, size_t spotCount);
  static const MatsyaPalette& paletteFor(MatsyaTheme theme);

private:
  TFT_eSPI&   _tft;
  TFT_eSprite _strip;
  MatsyaToast _toast;

  // Reusable Garmin-inspired UI primitives
  void drawCard(int16_t oy, int16_t x, int16_t y, int16_t w, int16_t h, const MatsyaPalette& pal, const char* headerTitle = nullptr);
  void drawBadge(int16_t oy, int16_t x, int16_t y, const char* text, uint16_t bg, uint16_t fg);
  void drawSoftKeyBar(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal,
                      const char* lblPrev, const char* lblNext, const char* lblLock, const char* lblPage);
  void drawLoadingBar(int16_t oy, int16_t x, int16_t y, int16_t w, int16_t h, uint8_t pct, uint16_t fillCol, const MatsyaPalette& pal);
  void drawToastOverlay(int16_t oy, const MatsyaPalette& pal);
  void drawSafetyBanner(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal);
  void drawOverlay(int16_t oy,
                   const MatsyaUiState& st,
                   const MatsyaPalette& pal,
                   const MarineBundle& bundle,
                   const GpsFix& gps,
                   const CompassState& compass,
                   const SyncProgress& sync);
  void drawSafetyOverlay(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal, const GpsFix& gps);
  void drawMobOverlay(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal, const GpsFix& gps, const CompassState& compass);
  void drawAnchorOverlay(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal, const GpsFix& gps);
  void drawMarineToolsOverlay(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal, const GpsFix& gps);
  void drawDiagnosticsOverlay(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal, const MarineBundle& bundle, const GpsFix& gps, const CompassState& compass);

  void drawPass(int16_t oy,
                const MatsyaUiState& st,
                const MatsyaPalette& pal,
                const MarineBundle& bundle,
                const GpsFix& gps,
                const CompassState& compass,
                const NavSolution& nav,
                const SyncProgress& sync);

  void drawTopbar(int16_t oy,
                  const MatsyaUiState& st,
                  const MatsyaPalette& pal,
                  const GpsFix& gps,
                  const char* pageName,
                  const char* badgeText,
                  uint16_t badgeCol);

  void drawHomeScreen(int16_t oy,
                      const MatsyaUiState& st,
                      const MatsyaPalette& pal,
                      const GpsFix& gps,
                      const CompassState& compass);

  void drawAppGridScreen(int16_t oy,
                         const MatsyaUiState& st,
                         const MatsyaPalette& pal,
                         const MarineBundle& bundle,
                         const GpsFix& gps,
                         const CompassState& compass);

  void drawAppIcon(int16_t cx,
                   int16_t cy,
                   uint8_t iconIdx,
                   uint16_t accent,
                   uint16_t fg,
                   uint16_t bg);

  void drawChartTelemetryStrip(int16_t oy,
                               const MatsyaUiState& st,
                               const MatsyaPalette& pal,
                               const MarineBundle& bundle,
                               const GpsFix& gps);

  void drawOverviewScreen(int16_t oy,
                          const MatsyaUiState& st,
                          const MatsyaPalette& pal,
                          const MarineBundle& bundle,
                          const GpsFix& gps);

  void drawMarineChartScreen(int16_t oy,
                             const MatsyaUiState& st,
                             const MatsyaPalette& pal,
                             const MarineBundle& bundle,
                             const GpsFix& gps,
                             const CompassState& compass,
                             const NavSolution& nav);

  void drawHotspotsScreen(int16_t oy,
                          const MatsyaUiState& st,
                          const MatsyaPalette& pal,
                          const GpsFix& gps);

  void drawCompassNavScreen(int16_t oy,
                            const MatsyaUiState& st,
                            const MatsyaPalette& pal,
                            const MarineBundle& bundle,
                            const GpsFix& gps,
                            const CompassState& compass);

  void drawConditionsScreen(int16_t oy,
                            const MatsyaUiState& st,
                            const MatsyaPalette& pal,
                            const MarineBundle& bundle,
                            const GpsFix& gps);

  void drawHarbourSyncScreen(int16_t oy,
                             const MatsyaUiState& st,
                             const MatsyaPalette& pal,
                             const MarineBundle& bundle,
                             const GpsFix& gps,
                             const SyncProgress& sync);

  void drawCompassCalScreen(int16_t oy,
                            const MatsyaUiState& st,
                            const MatsyaPalette& pal,
                            const GpsFix& gps,
                            const CompassState& compass);

  void drawDisplaySysScreen(int16_t oy,
                            const MatsyaUiState& st,
                            const MatsyaPalette& pal,
                            const MarineBundle& bundle,
                            const GpsFix& gps,
                            const CompassState& compass);
};
#endif
