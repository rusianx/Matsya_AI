#include "ui_chartplotter_v2.h"
#include "phase4_grid_data.h"
#include "marine_store.h"
#include "nav_engine.h"
#include "safety_gate.h"
#include "marine_features.h"
#include "ext_interfaces.h"

#ifdef ARDUINO
#include <math.h>
#include <stdio.h>
#include <string.h>

static const MatsyaPalette kMatsyaPalettes[3] = {
  // 0: MATSYA_THEME_LIGHT (DAY) — White, pale marine blue, dark navy sunlight contrast
  {
    0xF7DF, // bg (#EEF6FC pale marine tint)
    0xFFFF, // surface (crisp #FFFFFF)
    0xE77E, // surfaceMuted (pale blue card header)
    0xFFFF, // topbar (#FFFFFF)
    0xCE7C, // border (#C8DCEB)
    0x08E6, // text (deep navy #0B1F33)
    0x4AAA, // muted (slate marine #475467)
    0x0B59, // primary (high-contrast ocean blue #0B6BCB)
    0xE77F, // primaryBg (pale sky #E6F2FC)
    0x03A8, // success (#067647)
    0xEFFE, // successBg (#ECFDF3)
    0xB221, // warn (#B54708)
    0xB103, // danger (#B42318)
    0xC6FE, // ocean (pale marine blue water)
    0xF77B, // land (warm coastal cream)
    0x5B2E, // coast (crisp coastline stroke)
    0x1AFC, // gridHigh (#1D5FB4)
    0x5CDC, // gridMod (#5B9BE0)
    0xAE7E, // gridLow (#A9CDF2)
    0xC69C, // gridEmpty (#C5D3E2)
    0x0C4C, // pfzDot (#0F8A66)
    0x919D  // mpaPurple (#9333EA)
  },
  // 1: MATSYA_THEME_DARK (NIGHT) — Garmin Marine Pro obsidian & nautical slate palette
  {
    0x0842, // bg (#080C14 deep obsidian marine slate)
    0x10E5, // surface (#101D2C elevated Garmin instrument card)
    0x1987, // surfaceMuted (#18303C crisp card header / tile well)
    0x08A4, // topbar (#081522 deep helm status bar)
    0x2A6C, // border (#294D63 crisp steel-blue hairline border)
    0xFFFF, // text (crisp pure sunlight white)
    0x9D9A, // muted (cool slate blue-grey)
    0x363F, // primary (high-luminance Garmin cyan)
    0x09AD, // primaryBg
    0x1EC9, // success (crisp emerald green)
    0x0A46, // successBg
    0xFD22, // warn (vivid amber)
    0xFA28, // danger (coral emergency red)
    0x00A5, // ocean (rich deep Arabian Sea navy)
    0x1964, // land (distinct coastal olive-charcoal terrain)
    0x6E8E, // coast (crisp sunlight-legible shoreline contour)
    0x363F, // gridHigh (vivid cyan hotspot hatch)
    0x1C36, // gridMod
    0x1249, // gridLow
    0x1988, // gridEmpty
    0x1FC9, // pfzDot (emerald PFZ beacon)
    0xB39F  // mpaPurple
  },
  // 2: MATSYA_THEME_RED (RED) — Pure black background with red night-vision graphics
  {
    0x0000, // bg (pure #000000)
    0x1000, // surface (#100000)
    0x2000, // surfaceMuted (#200000)
    0x0800, // topbar (#080000)
    0x6800, // border (#680000)
    0xF800, // text (bright red #FF0000)
    0xA800, // muted (mid red)
    0xF940, // primary (vivid red-orange)
    0x2800, // primaryBg
    0xD800, // success
    0x2000, // successBg
    0xFA60, // warn
    0xF800, // danger
    0x0000, // ocean (black)
    0x1800, // land (dim red land)
    0x8000, // coast (red shore)
    0xF000, // gridHigh
    0xA000, // gridMod
    0x5800, // gridLow
    0x3800, // gridEmpty
    0xFA60, // pfzDot
    0x9000  // mpaPurple
  }
};

struct CoastPt { float lat; float lon; };

// High-resolution Maharashtra coastline (Dahanu -> Mumbai Harbour -> Ratnagiri -> Vengurla -> Goa)
static const CoastPt kMahaCoast[] = {
  {20.30f, 72.73f}, {20.16f, 72.73f}, {20.02f, 72.72f}, {19.96f, 72.70f},
  {19.86f, 72.71f}, {19.72f, 72.73f}, {19.62f, 72.74f}, {19.52f, 72.77f},
  {19.45f, 72.75f}, {19.34f, 72.79f}, {19.28f, 72.82f}, {19.20f, 72.78f},
  {19.12f, 72.81f}, {19.04f, 72.82f}, {18.96f, 72.80f}, {18.89f, 72.81f},
  {18.95f, 72.85f}, {19.04f, 72.92f}, {18.98f, 72.96f}, {18.87f, 72.92f},
  {18.82f, 72.93f}, {18.74f, 72.89f}, {18.65f, 72.87f}, {18.55f, 72.91f},
  {18.43f, 72.93f}, {18.30f, 72.96f}, {18.18f, 72.98f}, {18.08f, 73.01f},
  {17.98f, 73.02f}, {17.88f, 73.08f}, {17.80f, 73.11f}, {17.68f, 73.15f},
  {17.57f, 73.16f}, {17.45f, 73.20f}, {17.32f, 73.22f}, {17.20f, 73.24f},
  {17.09f, 73.27f}, {16.99f, 73.28f}, {16.89f, 73.31f}, {16.77f, 73.32f},
  {16.64f, 73.33f}, {16.52f, 73.34f}, {16.40f, 73.36f}, {16.30f, 73.38f},
  {16.18f, 73.41f}, {16.06f, 73.46f}, {15.96f, 73.53f}, {15.86f, 73.61f},
  {15.74f, 73.67f}, {15.58f, 73.74f}, {15.30f, 73.85f}
};
static constexpr uint8_t MAHA_COAST_N = sizeof(kMahaCoast) / sizeof(kMahaCoast[0]);

// Coastal islands & offshore forts/rocks
static const CoastPt kCoastIslands[] = {
  {18.96f, 72.93f}, // Elephanta
  {18.70f, 72.81f}, // Khanderi
  {18.30f, 72.95f}, // Janjira
  {17.82f, 73.09f}, // Suvarnadurg
  {16.04f, 73.45f}, // Sindhudurg
  {15.89f, 73.46f}  // Vengurla Rocks
};
static constexpr uint8_t COAST_ISLAND_N = sizeof(kCoastIslands) / sizeof(kCoastIslands[0]);

// Inland Sahyadri (Western Ghats) ridge hint
static const CoastPt kSahyadriRidge[] = {
  {20.20f, 73.35f}, {19.65f, 73.42f}, {19.05f, 73.38f}, {18.45f, 73.45f},
  {17.80f, 73.62f}, {17.15f, 73.68f}, {16.45f, 73.78f}, {15.75f, 73.98f}
};
static constexpr uint8_t SAHYADRI_N = sizeof(kSahyadriRidge) / sizeof(kSahyadriRidge[0]);

struct ChartBounds {
  float minLat, maxLat, minLon, maxLon;
};

static ChartBounds boundsForZoom(const MatsyaUiState& st) {
  ChartBounds b;
  if (st.chartZoomIdx == 0) {
    b = { 15.40f, 20.25f, 70.75f, 74.45f };
  } else {
    const uint8_t cnt = gMarineStore.cellCount ? gMarineStore.cellCount : 1;
    const RuntimePhase4Cell& c = gMarineStore.cells[st.selectedCellIdx % cnt];
    float halfLat = (st.chartZoomIdx == 1) ? 1.05f : 0.45f;
    float halfLon = (st.chartZoomIdx == 1) ? 0.90f : 0.40f;
    b = { c.lat - halfLat, c.lat + halfLat, c.lon - halfLon, c.lon + halfLon };
  }
  b.minLat += st.panLatOffset;
  b.maxLat += st.panLatOffset;
  b.minLon += st.panLonOffset;
  b.maxLon += st.panLonOffset;
  return b;
}

static inline int16_t lonToX(float lon, const ChartBounds& b, int16_t rw) {
  return (int16_t)lroundf(((lon - b.minLon) / (b.maxLon - b.minLon)) * (float)rw);
}

static inline int16_t latToY(float lat, const ChartBounds& b, int16_t ry, int16_t rh) {
  return ry + (int16_t)lroundf(((b.maxLat - lat) / (b.maxLat - b.minLat)) * (float)rh);
}

static void drawDashedSeg(TFT_eSprite& spr, int16_t oy, int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t col) {
  float dx = (float)(x1 - x0), dy = (float)(y1 - y0);
  float len = sqrtf(dx * dx + dy * dy);
  if (len < 1.0f) return;
  float ux = dx / len, uy = dy / len;
  for (float d = 0.0f; d < len; d += 7.0f) {
    float d2 = (d + 4.0f < len) ? (d + 4.0f) : len;
    spr.drawLine(x0 + (int16_t)(ux * d), y0 + (int16_t)(uy * d) - oy,
                 x0 + (int16_t)(ux * d2), y0 + (int16_t)(uy * d2) - oy, col);
  }
}

static void formatDist(double meters, bool nmMode, char* buf, size_t len) {
  if (nmMode) snprintf(buf, len, "%.1f nm", meters / 1852.0);
  else if (meters < 1000.0) snprintf(buf, len, "%d m", (int)lround(meters));
  else snprintf(buf, len, "%.1f km", meters / 1000.0);
}

MatsyaChartplotterUI::MatsyaChartplotterUI(TFT_eSPI& tft)
  : _tft(tft), _strip(&tft) {
  memset(&_toast, 0, sizeof(_toast));
}

void MatsyaChartplotterUI::showToast(const char* title, const char* body, uint8_t severity, uint32_t durationMs) {
  _toast.active    = true;
  _toast.severity  = severity;
  _toast.expiresMs = millis() + durationMs;
  snprintf(_toast.title, sizeof(_toast.title), "%s", title ? title : "ALERT");
  snprintf(_toast.body,  sizeof(_toast.body),  "%s", body ? body : "");
}

void MatsyaChartplotterUI::clearToast() {
  _toast.active = false;
}

void MatsyaChartplotterUI::begin(MatsyaTheme initialTheme) {
  {
    SpiBusGuard guard(SPI_DEV_TFT);
    if (!guard.acquired()) {
      return;
    }
    _tft.init();
    _tft.invertDisplay(MATSYA_TFT_INVERT != 0);
    _tft.setRotation(0);
    _tft.fillScreen(paletteFor(initialTheme).bg);
  }
  _strip.setColorDepth(16);
  void* stripPtr = _strip.createSprite(MATSYA_TFT_W, MATSYA_STRIP_H);
  Serial.printf("[ChartplotterV2] Initialized 240x320 ST7789 | stripSprite=%s | freeHeap=%lu B\n",
                stripPtr ? "OK" : "FAIL",
                static_cast<unsigned long>(ESP.getFreeHeap()));
}

MatsyaUiState MatsyaChartplotterUI::makeDefaultState() {
  MatsyaUiState st;
  memset(&st, 0, sizeof(st));
  st.screen           = MSCR_HOME;
  st.theme            = MATSYA_THEME_DARK;
  st.alerts           = MALERT_NONE;
  st.faultPreviewMask = MALERT_NONE;
  st.appGridCursor    = 0; // Tile 0 = Marine Chart
  st.selectedCellIdx  = 0; // Highest probability Phase 4 cell (28.2%)
  st.selectedSpotIdx  = 0;
  st.filterMode       = MFILT_ALL;
  st.filteredCursor   = 0;
  st.targetLocked     = true;
  st.sysCursor        = 0;
  st.chartZoomIdx     = 0; // Full Maharashtra Coast showing all 97 cells
  st.panMode          = false;
  st.panLatOffset     = 0.0f;
  st.panLonOffset     = 0.0f;
  st.unitsNm          = false;
  st.speedKmh         = false;
  st.sdPresent        = false;
  st.settingsDirty    = false;
  st.cfgMaxWaveM      = 2.2f;
  st.cfgMaxWindKnots  = 22.0f;
  st.activeBtnMask    = 0;
  st.activeBtnUntilMs = 0;
  st.showGrid         = true;
  st.showPfz          = true;
  st.showLanding      = true;
  st.showBathy        = true;
  st.showMpa          = true;
  st.showTrack        = true;
  st.showWaypoints    = true;
  st.showBoat         = true;
  st.activeOverlay    = MOVL_NONE;
  st.overlayCursor    = 0;
  st.toolsTab         = 0;
  st.cfgMagDeclDeg    = MAG_DECLINATION_DEG;
  st.cfgAutoSync      = true;
  st.diagGpsChars     = 0;
  st.diagSyncOkCount  = 0;
  st.diagSyncFailCount = 0;
  st.diagWifiActive   = false;
  snprintf(st.diagLastSyncErr, sizeof(st.diagLastSyncErr), "None");
  return st;
}

const MatsyaPalette& MatsyaChartplotterUI::paletteFor(MatsyaTheme theme) {
  uint8_t idx = (uint8_t)theme;
  if (idx > (uint8_t)MATSYA_THEME_RED) idx = 0;
  return kMatsyaPalettes[idx];
}

void MatsyaChartplotterUI::handleKey(MatsyaUiState& st, MatsyaUiKey key, size_t /*spotCount*/) {
  if (key == MKEY_DOUBLE_THEME) {
    st.theme = (MatsyaTheme)(((uint8_t)st.theme + 1) % 3);
    st.settingsDirty = true;
    return;
  }
  if (key == MKEY_LONG_SYNC) {
    st.screen = MSCR_HARBOUR_SYNC;
    return;
  }
  if (key == MKEY_LONG_CAL) {
    st.activeOverlay = MOVL_NONE;
    st.screen = MSCR_COMPASS_CAL;
    return;
  }
  if (st.activeOverlay != MOVL_NONE) {
    if (key == MKEY_PAGE) {
      st.activeOverlay = MOVL_NONE;
      st.overlayCursor = 0;
    } else if (key == MKEY_PREV) {
      st.overlayCursor = (st.overlayCursor == 0) ? 15 : (st.overlayCursor - 1);
    } else if (key == MKEY_NEXT) {
      st.overlayCursor = (st.overlayCursor + 1) % 16;
    } else if (st.activeOverlay == MOVL_MARINE_TOOLS && (key == MKEY_LONG_NEXT || key == MKEY_LONG_PREV)) {
      st.toolsTab = (st.toolsTab + 1) % 3;
      st.overlayCursor = 0;
    }
    return;
  }
  if (key == MKEY_PAGE) {
    st.panMode = false;
    if (st.screen == MSCR_APP_GRID) {
      st.screen = MSCR_MARINE_CHART;
    } else {
      st.screen = MSCR_APP_GRID;
    }
    return;
  }

  switch (st.screen) {
    case MSCR_HOME:
      if (key == MKEY_LOCK) st.screen = MSCR_MARINE_CHART;
      else if (key == MKEY_LONG_PREV) { st.activeOverlay = MOVL_SAFETY; st.overlayCursor = 0; }
      else if (key == MKEY_LONG_NEXT) { st.activeOverlay = MOVL_MARINE_TOOLS; st.overlayCursor = 0; st.toolsTab = 0; }
      else if (key == MKEY_NEXT || key == MKEY_PREV) st.screen = MSCR_APP_GRID;
      break;

    case MSCR_APP_GRID:
      if (key == MKEY_PREV) {
        st.appGridCursor = (st.appGridCursor == 0) ? 8 : (st.appGridCursor - 1);
      } else if (key == MKEY_NEXT) {
        st.appGridCursor = (st.appGridCursor + 1) % 9;
      } else if (key == MKEY_LONG_PREV) {
        st.appGridCursor = (st.appGridCursor + 6) % 9;
      } else if (key == MKEY_LONG_NEXT) {
        st.appGridCursor = (st.appGridCursor + 3) % 9;
      } else if (key == MKEY_LOCK) {
        switch (st.appGridCursor % 9) {
          case 0: st.screen = MSCR_MARINE_CHART; break;
          case 1: st.screen = MSCR_COMPASS_NAV; break;
          case 2: st.screen = MSCR_HOTSPOTS; break;
          case 3: st.screen = MSCR_SEA_CONDITIONS; break;
          case 4: st.screen = MSCR_OVERVIEW; break;
          case 5: st.activeOverlay = MOVL_MARINE_TOOLS; st.overlayCursor = 0; st.toolsTab = 0; break;
          case 6: st.screen = MSCR_HARBOUR_SYNC; break;
          case 7: st.screen = MSCR_COMPASS_CAL; break;
          case 8:
          default: st.screen = MSCR_DISPLAY_SYS; break;
        }
      }
      break;

    case MSCR_OVERVIEW:
      if (key == MKEY_LOCK) st.screen = MSCR_MARINE_CHART;
      else if (key == MKEY_LONG_PREV) { st.activeOverlay = MOVL_SAFETY; st.overlayCursor = 0; }
      else if (key == MKEY_LONG_NEXT) { st.activeOverlay = MOVL_MARINE_TOOLS; st.overlayCursor = 0; st.toolsTab = 0; }
      else if (key == MKEY_NEXT) st.screen = MSCR_HOTSPOTS;
      else if (key == MKEY_PREV) st.screen = MSCR_SEA_CONDITIONS;
      break;

    case MSCR_MARINE_CHART:
      if (key == MKEY_LONG_PREV) {
        st.chartZoomIdx = (st.chartZoomIdx + 1) % 3;
        st.panMode      = false;
        st.panLatOffset = 0.0f;
        st.panLonOffset = 0.0f;
      } else if (key == MKEY_LONG_NEXT) {
        st.panMode = !st.panMode;
        if (!st.panMode) {
          st.panLatOffset = 0.0f;
          st.panLonOffset = 0.0f;
        }
      } else if (st.panMode) {
        float step = (st.chartZoomIdx == 0) ? 0.35f : ((st.chartZoomIdx == 1) ? 0.22f : 0.12f);
        if (key == MKEY_PREV)      st.panLatOffset += step;
        else if (key == MKEY_NEXT) st.panLatOffset -= step;
        else if (key == MKEY_LOCK) st.chartZoomIdx = (st.chartZoomIdx + 1) % 3;
      } else {
        const uint8_t cnt = gMarineStore.cellCount ? gMarineStore.cellCount : 1;
        if (key == MKEY_PREV) {
          st.selectedCellIdx = (st.selectedCellIdx == 0) ? (cnt - 1) : (st.selectedCellIdx - 1);
        } else if (key == MKEY_NEXT) {
          st.selectedCellIdx = (st.selectedCellIdx + 1) % cnt;
        } else if (key == MKEY_LOCK) {
          st.targetLocked = !st.targetLocked;
        }
      }
      break;

    case MSCR_HOTSPOTS: {
      if (key == MKEY_LONG_NEXT) {
        st.filterMode     = (st.filterMode + 1) % MFILT_COUNT;
        st.filteredCursor = 0;
      } else if (key == MKEY_LONG_PREV) {
        st.filterMode     = (st.filterMode == 0) ? (MFILT_COUNT - 1) : (st.filterMode - 1);
        st.filteredCursor = 0;
      } else if (key == MKEY_PREV) {
        if (st.filteredCursor > 0) --st.filteredCursor;
        else st.filteredCursor = (gMarineStore.cellCount > 0) ? (gMarineStore.cellCount - 1) : 0;
      } else if (key == MKEY_NEXT) {
        ++st.filteredCursor;
      } else if (key == MKEY_LOCK) {
        st.targetLocked = true;
        st.screen = MSCR_COMPASS_NAV;
      }
      break;
    }

    case MSCR_COMPASS_NAV: {
      const uint8_t cnt = gMarineStore.cellCount ? gMarineStore.cellCount : 1;
      if (key == MKEY_LONG_PREV) {
        st.activeOverlay = MOVL_SAFETY;
        st.overlayCursor = 0;
      } else if (key == MKEY_LONG_NEXT) {
        st.speedKmh = !st.speedKmh;
        st.settingsDirty = true;
      } else if (key == MKEY_PREV) {
        st.selectedCellIdx = (st.selectedCellIdx == 0) ? (cnt - 1) : (st.selectedCellIdx - 1);
      } else if (key == MKEY_NEXT) {
        st.selectedCellIdx = (st.selectedCellIdx + 1) % cnt;
      } else if (key == MKEY_LOCK) {
        st.targetLocked = !st.targetLocked;
      }
      break;
    }

    case MSCR_SEA_CONDITIONS:
      if (key == MKEY_LOCK) st.screen = MSCR_HARBOUR_SYNC;
      else if (key == MKEY_LONG_PREV) { st.activeOverlay = MOVL_SAFETY; st.overlayCursor = 0; }
      else if (key == MKEY_LONG_NEXT) { st.activeOverlay = MOVL_ANCHOR; st.overlayCursor = 0; }
      break;

    case MSCR_HARBOUR_SYNC:
    case MSCR_COMPASS_CAL:
      if (key == MKEY_LOCK) st.screen = MSCR_OVERVIEW;
      break;

    case MSCR_DISPLAY_SYS:
      if (key == MKEY_PREV) st.sysCursor = (st.sysCursor == 0) ? 19 : (st.sysCursor - 1);
      else if (key == MKEY_NEXT) st.sysCursor = (st.sysCursor + 1) % 20;
      else if (key == MKEY_LOCK) {
        switch (st.sysCursor) {
          case 0:  st.showGrid = !st.showGrid; st.settingsDirty = true; break;
          case 1:  st.showPfz = !st.showPfz; st.settingsDirty = true; break;
          case 2:  st.showLanding = !st.showLanding; st.settingsDirty = true; break;
          case 3:  st.showBathy = !st.showBathy; st.settingsDirty = true; break;
          case 4:  st.showMpa = !st.showMpa; st.settingsDirty = true; break;
          case 5:  st.showTrack = !st.showTrack; st.settingsDirty = true; break;
          case 6:  st.showWaypoints = !st.showWaypoints; st.settingsDirty = true; break;
          case 7:  st.showBoat = !st.showBoat; st.settingsDirty = true; break;
          case 8:  st.theme = (MatsyaTheme)(((uint8_t)st.theme + 1) % 3); st.settingsDirty = true; break;
          case 9:  st.unitsNm = !st.unitsNm; st.settingsDirty = true; break;
          case 10: st.speedKmh = !st.speedKmh; st.settingsDirty = true; break;
          case 11: {
            static const float kDecl[7] = { -2.0f, -1.5f, -1.0f, -0.5f, 0.0f, 0.5f, 1.0f };
            uint8_t idx = 0;
            for (uint8_t j = 0; j < 7; ++j) {
              if (fabsf(st.cfgMagDeclDeg - kDecl[j]) < 0.15f) { idx = (j + 1) % 7; break; }
            }
            st.cfgMagDeclDeg = kDecl[idx];
            st.settingsDirty = true;
            break;
          }
          case 12: st.cfgAutoSync = !st.cfgAutoSync; st.settingsDirty = true; break;
          case 13: {
            static const float kWave[6] = { 1.5f, 2.0f, 2.2f, 2.5f, 3.0f, 3.5f };
            uint8_t idx = 0;
            for (uint8_t j = 0; j < 6; ++j) {
              if (fabsf(st.cfgMaxWaveM - kWave[j]) < 0.08f) { idx = (j + 1) % 6; break; }
            }
            st.cfgMaxWaveM = kWave[idx];
            st.settingsDirty = true;
            break;
          }
          case 14: st.activeOverlay = MOVL_SAFETY; st.overlayCursor = 0; break;
          case 15: st.activeOverlay = MOVL_MARINE_TOOLS; st.overlayCursor = 0; st.toolsTab = 0; break;
          case 16: st.activeOverlay = MOVL_ANCHOR; st.overlayCursor = 0; break;
          case 17: st.activeOverlay = MOVL_DIAGNOSTICS; st.overlayCursor = 0; break;
          case 18:
            // Non-destructive QA preview cycle (never touches live st.alerts or gSafetyGate)
            if (st.faultPreviewMask == MALERT_NONE)          st.faultPreviewMask = MALERT_NO_GPS;
            else if (st.faultPreviewMask == MALERT_NO_GPS)   st.faultPreviewMask = MALERT_NO_SD;
            else if (st.faultPreviewMask == MALERT_NO_SD)    st.faultPreviewMask = MALERT_NO_COMPASS;
            else if (st.faultPreviewMask == MALERT_NO_COMPASS) st.faultPreviewMask = MALERT_NO_WIFI;
            else if (st.faultPreviewMask == MALERT_NO_WIFI)  st.faultPreviewMask = MALERT_BAD_BUNDLE;
            else                                             st.faultPreviewMask = MALERT_NONE;
            break;
          case 19:
          default:
            // MOB trigger handled directly in main.cpp so GPS coordinates & NVS persist immediately
            break;
        }
      }
      break;

    default:
      break;
  }
}

void MatsyaChartplotterUI::render(const MatsyaUiState& st,
                                  const MarineBundle& bundle,
                                  const GpsFix& gps,
                                  const CompassState& compass,
                                  const NavSolution& nav,
                                  const SyncProgress& sync) {
  const MatsyaPalette& pal = paletteFor(st.theme);
  drawPass(0, st, pal, bundle, gps, compass, nav, sync);
  drawPass(MATSYA_STRIP_H, st, pal, bundle, gps, compass, nav, sync);
}

void MatsyaChartplotterUI::drawPass(int16_t oy,
                                    const MatsyaUiState& st,
                                    const MatsyaPalette& pal,
                                    const MarineBundle& bundle,
                                    const GpsFix& gps,
                                    const CompassState& compass,
                                    const NavSolution& nav,
                                    const SyncProgress& sync) {
  SpiBusGuard guard(SPI_DEV_TFT);
  _strip.fillSprite(pal.bg);

  if (st.activeOverlay != MOVL_NONE) {
    drawOverlay(oy, st, pal, bundle, gps, compass, sync);
  } else {
    switch (st.screen) {
      case MSCR_HOME:           drawHomeScreen(oy, st, pal, gps, compass); break;
      case MSCR_APP_GRID:       drawAppGridScreen(oy, st, pal, bundle, gps, compass); break;
      case MSCR_OVERVIEW:       drawOverviewScreen(oy, st, pal, bundle, gps); break;
      case MSCR_MARINE_CHART:   drawMarineChartScreen(oy, st, pal, bundle, gps, compass, nav); break;
      case MSCR_HOTSPOTS:       drawHotspotsScreen(oy, st, pal, gps); break;
      case MSCR_COMPASS_NAV:    drawCompassNavScreen(oy, st, pal, bundle, gps, compass); break;
      case MSCR_SEA_CONDITIONS: drawConditionsScreen(oy, st, pal, bundle, gps); break;
      case MSCR_HARBOUR_SYNC:   drawHarbourSyncScreen(oy, st, pal, bundle, gps, sync); break;
      case MSCR_COMPASS_CAL:    drawCompassCalScreen(oy, st, pal, gps, compass); break;
      case MSCR_DISPLAY_SYS:    drawDisplaySysScreen(oy, st, pal, bundle, gps, compass); break;
      default:                  drawMarineChartScreen(oy, st, pal, bundle, gps, compass, nav); break;
    }

    if (st.screen == MSCR_OVERVIEW || st.screen == MSCR_MARINE_CHART || st.screen == MSCR_COMPASS_NAV) {
      drawSafetyBanner(oy, st, pal);
    }
  }

  drawToastOverlay(oy, pal);
  _strip.pushSprite(0, oy);
}

void MatsyaChartplotterUI::drawCard(int16_t oy, int16_t x, int16_t y, int16_t w, int16_t h,
                                    const MatsyaPalette& pal, const char* headerTitle) {
  int16_t sy = y - oy;
  if (sy >= MATSYA_STRIP_H || sy + h <= 0) return;
  _strip.fillRect(x, sy, w, h, pal.surface);
  _strip.drawRect(x, sy, w, h, pal.border);
  if (headerTitle != nullptr) {
    _strip.fillRect(x, sy, w, 18, pal.surfaceMuted);
    _strip.setTextDatum(ML_DATUM);
    _strip.setTextColor(pal.text, pal.surfaceMuted);
    _strip.drawString(headerTitle, x + 6, sy + 9, 1);
  }
}

void MatsyaChartplotterUI::drawBadge(int16_t oy, int16_t x, int16_t y, const char* text, uint16_t bg, uint16_t fg) {
  int16_t sy = y - oy;
  if (sy >= MATSYA_STRIP_H || sy + 14 <= 0 || !text) return;
  int16_t bw = (int16_t)strlen(text) * 6 + 8;
  _strip.fillRect(x, sy, bw, 14, bg);
  _strip.setTextDatum(MC_DATUM);
  _strip.setTextColor(fg, bg);
  _strip.drawString(text, x + bw / 2, sy + 7, 1);
}

void MatsyaChartplotterUI::drawLoadingBar(int16_t oy, int16_t x, int16_t y, int16_t w, int16_t h,
                                          uint8_t pct, uint16_t fillCol, const MatsyaPalette& pal) {
  int16_t sy = y - oy;
  if (sy >= MATSYA_STRIP_H || sy + h <= 0) return;
  _strip.drawRect(x, sy, w, h, pal.border);
  int16_t fw = ((w - 4) * (int16_t)((pct > 100) ? 100 : pct)) / 100;
  if (fw > 0) _strip.fillRect(x + 2, sy + 2, fw, h - 4, fillCol);
}

void MatsyaChartplotterUI::drawSoftKeyBar(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal,
                                          const char* lblPrev, const char* lblNext,
                                          const char* lblLock, const char* lblPage) {
  int16_t fy = 296 - oy;
  if (fy >= MATSYA_STRIP_H || fy + 24 <= 0) return;
  _strip.fillRect(0, fy, MATSYA_TFT_W, 24, pal.topbar);
  _strip.drawFastHLine(0, fy, MATSYA_TFT_W, pal.border);

  const bool highlightOn = (st.activeBtnMask != 0) && (static_cast<int32_t>(millis() - st.activeBtnUntilMs) < 0);
  const char* const lbls[4] = { lblPrev, lblNext, lblLock, lblPage };
  for (uint8_t i = 0; i < 4; ++i) {
    int16_t px = 3 + i * 59;
    bool pressed = highlightOn && ((st.activeBtnMask & (1U << i)) != 0);
    uint16_t bg  = pressed ? pal.primary : pal.surfaceMuted;
    uint16_t fg  = pressed ? 0xFFFF      : pal.text;
    _strip.fillRect(px, fy + 3, 56, 18, bg);
    _strip.drawRect(px, fy + 3, 56, 18, pressed ? pal.text : pal.border);
    _strip.setTextDatum(MC_DATUM);
    _strip.setTextColor(fg, bg);
    _strip.drawString(lbls[i], px + 28, fy + 12, 1);
  }
}

void MatsyaChartplotterUI::drawToastOverlay(int16_t oy, const MatsyaPalette& pal) {
  if (!_toast.active) return;
  if (static_cast<int32_t>(millis() - _toast.expiresMs) >= 0) {
    _toast.active = false;
    return;
  }
  int16_t ty = 32 - oy;
  if (ty >= MATSYA_STRIP_H || ty + 38 <= 0) return;
  uint16_t accent = (_toast.severity == MTOAST_CRIT) ? pal.danger
                  : ((_toast.severity == MTOAST_WARN) ? pal.warn : pal.primary);
  _strip.fillRect(10, ty, MATSYA_TFT_W - 20, 36, pal.surface);
  _strip.drawRect(10, ty, MATSYA_TFT_W - 20, 36, accent);
  _strip.fillRect(10, ty, 5, 36, accent);
  _strip.setTextDatum(TL_DATUM);
  _strip.setTextColor(accent, pal.surface);
  _strip.drawString(_toast.title, 20, ty + 5, 1);
  _strip.setTextColor(pal.text, pal.surface);
  _strip.drawString(_toast.body, 20, ty + 18, 1);
}

void MatsyaChartplotterUI::drawSafetyBanner(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal) {
  const SafetyAlertRecord* top = gSafetyGate.highestUnacked();
  if (!top || top->severity < SG_WARNING) return;

  const int16_t baseY = (st.screen == MSCR_MARINE_CHART) ? 50 : 24;
  const int16_t sy = baseY - oy;
  if (sy >= MATSYA_STRIP_H || sy + 16 <= 0) return;

  const uint16_t bg = (top->severity == SG_CRITICAL) ? pal.danger : pal.warn;
  _strip.fillRect(0, sy, MATSYA_TFT_W, 16, bg);
  _strip.drawFastHLine(0, sy + 15, MATSYA_TFT_W, 0xFFFF);

  char msg[42];
  snprintf(msg, sizeof(msg), "%s: %.28s", SafetyGateManager::severityLabel(top->severity), top->title);
  _strip.setTextDatum(ML_DATUM);
  _strip.setTextColor(0xFFFF, bg);
  _strip.drawString(msg, 6, sy + 8, 1);

  _strip.setTextDatum(MR_DATUM);
  char cnt[10];
  snprintf(cnt, sizeof(cnt), "U:%u", gSafetyGate.unackedCount());
  _strip.drawString(cnt, MATSYA_TFT_W - 6, sy + 8, 1);
}

void MatsyaChartplotterUI::drawOverlay(int16_t oy,
                                       const MatsyaUiState& st,
                                       const MatsyaPalette& pal,
                                       const MarineBundle& bundle,
                                       const GpsFix& gps,
                                       const CompassState& compass,
                                       const SyncProgress& sync) {
  (void)bundle;
  (void)sync;
  switch (st.activeOverlay) {
    case MOVL_MOB:
      drawMobOverlay(oy, st, pal, gps, compass);
      break;
    case MOVL_ANCHOR:
      drawAnchorOverlay(oy, st, pal, gps);
      break;
    case MOVL_MARINE_TOOLS:
      drawMarineToolsOverlay(oy, st, pal, gps);
      break;
    case MOVL_DIAGNOSTICS:
      drawDiagnosticsOverlay(oy, st, pal, bundle, gps, compass);
      break;
    case MOVL_SAFETY:
    default:
      drawSafetyOverlay(oy, st, pal, gps);
      break;
  }
}

void MatsyaChartplotterUI::drawSafetyOverlay(int16_t oy, const MatsyaUiState& st, const MatsyaPalette& pal, const GpsFix& gps) {
  const uint8_t maxSev = gSafetyGate.highestActiveSeverity();
  const char* sevBadge = (maxSev == SG_CRITICAL) ? "CRIT" : ((maxSev == SG_WARNING) ? "WARN" : "SAFE");
  const uint16_t sevCol = (maxSev == SG_CRITICAL) ? pal.danger : ((maxSev == SG_WARNING) ? pal.warn : pal.success);
  drawTopbar(oy, st, pal, gps, "SafetyGate", sevBadge, sevCol);

  // Summary strip y=27..63
  int16_t sy = 27 - oy;
  if (sy < MATSYA_STRIP_H && sy + 36 > 0) {
    drawCard(oy, 6, 27, MATSYA_TFT_W - 12, 34, pal, nullptr);
    char l1[40], l2[40];
    const float coastM = gSafetyGate.coastDistanceMeters(gps.latitude, gps.longitude);
    if (coastM >= 0.0f) {
      snprintf(l1, sizeof(l1), "Active:%u Unack:%u | Coast:%.0fm",
               gSafetyGate.activeCount(), gSafetyGate.unackedCount(), coastM);
    } else {
      snprintf(l1, sizeof(l1), "Active:%u Unack:%u | Coast:--",
               gSafetyGate.activeCount(), gSafetyGate.unackedCount());
    }
    snprintf(l2, sizeof(l2), "Hist:%u/16 | Independent of ML", gSafetyGate.historyCount());
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(l1, 12, sy + 5, 1);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(l2, 12, sy + 18, 1);
  }

  // Active Conditions & History list y=65..290 (5 visible cards x 42px)
  const uint8_t actCnt = gSafetyGate.activeCount();
  const uint8_t histCnt = gSafetyGate.historyCount();
  const uint8_t totalItems = actCnt + histCnt;
  if (totalItems == 0) {
    drawCard(oy, 6, 68, MATSYA_TFT_W - 12, 54, pal, "ALL CLEAR");
    int16_t cy = 88 - oy;
    if (cy < MATSYA_STRIP_H && cy + 28 > 0) {
      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(pal.success, pal.surface);
      _strip.drawString("No safety warnings triggered.", 12, cy + 4, 1);
      _strip.setTextColor(pal.muted, pal.surface);
      _strip.drawString("Monitoring GNSS, Sea, Coast & MPA.", 12, cy + 18, 1);
    }
  } else {
    const uint8_t cursor = st.overlayCursor % totalItems;
    const uint8_t startIdx = (cursor >= 4) ? (cursor - 4) : 0;
    for (uint8_t row = 0; row < 5; ++row) {
      const uint8_t idx = startIdx + row;
      if (idx >= totalItems) break;
      const bool isAct = (idx < actCnt);
      const SafetyAlertRecord* rec = isAct ? gSafetyGate.activeAt(idx) : gSafetyGate.historyAt(idx - actCnt);
      if (!rec) continue;
      const int16_t y = 65 + row * 44;
      const int16_t rsy = y - oy;
      if (rsy >= MATSYA_STRIP_H || rsy + 41 <= 0) continue;

      const bool sel = (idx == cursor);
      const uint16_t scol = (rec->severity == SG_CRITICAL) ? pal.danger
                          : ((rec->severity == SG_WARNING) ? pal.warn : pal.primary);
      _strip.fillRect(6, rsy, MATSYA_TFT_W - 12, 41, sel ? pal.primaryBg : pal.surface);
      _strip.drawRect(6, rsy, MATSYA_TFT_W - 12, 41, sel ? pal.primary : pal.border);
      _strip.fillRect(6, rsy, 4, 41, scol);

      char hdr[36];
      snprintf(hdr, sizeof(hdr), "%s %s%s",
               SafetyGateManager::severityLabel(rec->severity),
               rec->title,
               isAct ? (rec->acknowledged ? " [ACK]" : " [NEW]") : " [HIS]");
      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(scol, sel ? pal.primaryBg : pal.surface);
      _strip.drawString(hdr, 14, rsy + 4, 1);

      _strip.setTextColor(pal.text, sel ? pal.primaryBg : pal.surface);
      _strip.drawString(rec->detail, 14, rsy + 16, 1);
      _strip.setTextColor(pal.muted, sel ? pal.primaryBg : pal.surface);
      _strip.drawString(rec->action, 14, rsy + 28, 1);
    }
  }

  drawSoftKeyBar(oy, st, pal, "PRV:UP", "NXT:DN", "LCK:ACK", "PGE:CLS");
}

void MatsyaChartplotterUI::drawMobOverlay(int16_t oy,
                                          const MatsyaUiState& st,
                                          const MatsyaPalette& pal,
                                          const GpsFix& gps,
                                          const CompassState& compass) {
  const MobState& mb = gMarineFeatures.mob();
  drawTopbar(oy, st, pal, gps, "MOB Alert", mb.active ? "EMERGENCY" : "STANDBY", mb.active ? pal.danger : pal.muted);

  int16_t sy = 28 - oy;
  if (sy < MATSYA_STRIP_H && sy + 44 > 0) {
    const uint16_t bg = mb.active ? pal.danger : pal.surfaceMuted;
    const uint16_t fg = mb.active ? 0xFFFF : pal.text;
    _strip.fillRect(6, sy, MATSYA_TFT_W - 12, 42, bg);
    _strip.drawRect(6, sy, MATSYA_TFT_W - 12, 42, pal.danger);
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(fg, bg);
    _strip.drawString(mb.active ? "MAN OVERBOARD ACTIVE" : "NO ACTIVE MOB", 12, sy + 6, 2);
    char sub[38];
    if (mb.active) {
      snprintf(sub, sizeof(sub), "%.5fN %.5fE (%02u:%02uZ)", mb.lat, mb.lon, mb.utcHour, mb.utcMin);
    } else {
      snprintf(sub, sizeof(sub), "Hold PREV+NEXT 1.5s to mark MOB");
    }
    _strip.drawString(sub, 12, sy + 27, 1);
  }

  int16_t my = 76 - oy;
  if (my < MATSYA_STRIP_H && my + 128 > 0) {
    drawCard(oy, 6, 76, MATSYA_TFT_W - 12, 126, pal, "RESCUE GUIDANCE");
    char r1[34], r2[34], r3[38];
    if (mb.active) {
      char dbuf[14];
      formatDist(mb.distMeters, st.unitsNm, dbuf, sizeof(dbuf));
      const float rel = NavMath::computeRelativeSteeringDeg(mb.bearingDeg, compass.trueHeading);
      const char* cue = (fabsf(rel) <= 5.0f) ? "STRAIGHT" : ((rel > 0.0f) ? "STEER RIGHT" : "STEER LEFT");
      snprintf(r1, sizeof(r1), "RNG %s  BRG %03d T", dbuf, (int)lroundf(mb.bearingDeg));
      snprintf(r2, sizeof(r2), "STEER %+04d (%s)", (int)lroundf(rel), cue);
      snprintf(r3, sizeof(r3), "Persisted NVS | Boat %.1fkt", gps.sogKnots);
    } else {
      snprintf(r1, sizeof(r1), "Range: --   Bearing: --");
      snprintf(r2, sizeof(r2), "Trigger: Hold PREV+NEXT 1.5s");
      snprintf(r3, sizeof(r3), "Locks GNSS pos immediately to NVS");
    }
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(mb.active ? pal.danger : pal.text, pal.surface);
    _strip.drawString(r1, 12, my + 26, 2);
    _strip.setTextColor(pal.primary, pal.surface);
    _strip.drawString(r2, 12, my + 56, 2);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(r3, 12, my + 90, 1);
  }

  drawSoftKeyBar(oy, st, pal, "PRV:MAP", "NXT:NAV", mb.active ? "LCK:CLR" : "LCK:MRK", "PGE:CLS");
}

void MatsyaChartplotterUI::drawAnchorOverlay(int16_t oy,
                                             const MatsyaUiState& st,
                                             const MatsyaPalette& pal,
                                             const GpsFix& gps) {
  const AnchorWatchState& aw = gMarineFeatures.anchor();
  const char* bTxt = !aw.active ? "OFF" : (aw.dragging ? "DRAG!" : "HOLD");
  const uint16_t bCol = !aw.active ? pal.muted : (aw.dragging ? pal.danger : pal.success);
  drawTopbar(oy, st, pal, gps, "AnchorWatch", bTxt, bCol);

  drawCard(oy, 6, 28, MATSYA_TFT_W - 12, 152, pal, "ANCHOR SWING MONITOR");
  int16_t cy = 48 - oy;
  if (cy < MATSYA_STRIP_H && cy + 132 > 0) {
    char s1[36], s2[36], s3[36], s4[38];
    snprintf(s1, sizeof(s1), "State: %s", !aw.active ? "STANDBY" : (aw.dragging ? "ALARM - DRAGGING!" : "HOLDING POSITION"));
    snprintf(s2, sizeof(s2), "Radius: %.0fm (+%.0fm HDOP margin)", aw.radiusM, aw.hdopMarginM);
    if (aw.active) {
      snprintf(s3, sizeof(s3), "Drift: %.1fm | Max: %.1fm", aw.currentDistM, aw.maxDriftM);
      snprintf(s4, sizeof(s4), "Drop: %.4fN %.4fE", aw.anchorLat, aw.anchorLon);
    } else {
      snprintf(s3, sizeof(s3), "Requires valid GPS fix to arm");
      snprintf(s4, sizeof(s4), "PRV/NXT adjusts radius (+/-10m)");
    }
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(aw.dragging ? pal.danger : (aw.active ? pal.success : pal.text), pal.surface);
    _strip.drawString(s1, 12, cy + 4, 2);
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(s2, 12, cy + 30, 1);
    _strip.drawString(s3, 12, cy + 48, 1);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(s4, 12, cy + 66, 1);

    const float limit = aw.radiusM + aw.hdopMarginM;
    const uint8_t pct = (aw.active && limit > 1.0f)
                      ? (uint8_t)fminf(100.0f, (aw.currentDistM / limit) * 100.0f)
                      : 0;
    drawLoadingBar(oy, 14, 144, MATSYA_TFT_W - 28, 12, pct, aw.dragging ? pal.danger : pal.primary, pal);
  }

  drawCard(oy, 6, 188, MATSYA_TFT_W - 12, 92, pal, "NOTES");
  int16_t ny = 212 - oy;
  if (ny < MATSYA_STRIP_H && ny + 64 > 0) {
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString("HDOP margin stops GPS wander false", 12, ny + 2, 1);
    _strip.drawString("alarms while boat swings at anchor.", 12, ny + 16, 1);
    _strip.drawString("Drag triggers SafetyGate CRITICAL.", 12, ny + 34, 1);
  }

  drawSoftKeyBar(oy, st, pal, "PRV:-10", "NXT:+10", aw.active ? "LCK:STP" : "LCK:SET", "PGE:CLS");
}

void MatsyaChartplotterUI::drawMarineToolsOverlay(int16_t oy,
                                                  const MatsyaUiState& st,
                                                  const MatsyaPalette& pal,
                                                  const GpsFix& gps) {
  const char* const tabNames[3] = { "Waypoints", "Trip Comp", "Harbours" };
  drawTopbar(oy, st, pal, gps, tabNames[st.toolsTab % 3], "TOOLS", pal.primary);

  // Tab pill strip y=27..47
  int16_t ty = 27 - oy;
  if (ty < MATSYA_STRIP_H && ty + 20 > 0) {
    for (uint8_t t = 0; t < 3; ++t) {
      const int16_t x = 6 + t * 77;
      const bool act = ((st.toolsTab % 3) == t);
      _strip.fillRect(x, ty, 74, 18, act ? pal.primary : pal.surfaceMuted);
      _strip.drawRect(x, ty, 74, 18, act ? pal.primary : pal.border);
      _strip.setTextDatum(MC_DATUM);
      _strip.setTextColor(act ? 0xFFFF : pal.text, act ? pal.primary : pal.surfaceMuted);
      _strip.drawString(tabNames[t], x + 37, ty + 9, 1);
    }
  }

  if ((st.toolsTab % 3) == 0) {
    // Waypoints Manager (Row 0 = [+ MARK BOAT POS], then used slots)
    uint8_t usedIdx[MAX_WAYPOINTS];
    uint8_t usedCnt = 0;
    for (uint8_t i = 0; i < MAX_WAYPOINTS; ++i) {
      if (gMarineFeatures.waypointAt(i)) usedIdx[usedCnt++] = i;
    }
    const uint8_t totalRows = 1 + usedCnt;
    const uint8_t cursor = st.overlayCursor % totalRows;
    const uint8_t startRow = (cursor >= 5) ? (cursor - 5) : 0;

    for (uint8_t r = 0; r < 6; ++r) {
      const uint8_t row = startRow + r;
      if (row >= totalRows) break;
      const int16_t y = 50 + r * 39;
      const int16_t rsy = y - oy;
      if (rsy >= MATSYA_STRIP_H || rsy + 36 <= 0) continue;
      const bool sel = (row == cursor);

      _strip.fillRect(6, rsy, MATSYA_TFT_W - 12, 36, sel ? pal.primaryBg : pal.surface);
      _strip.drawRect(6, rsy, MATSYA_TFT_W - 12, 36, sel ? pal.primary : pal.border);
      _strip.setTextDatum(TL_DATUM);

      if (row == 0) {
        _strip.setTextColor(pal.primary, sel ? pal.primaryBg : pal.surface);
        _strip.drawString("+ MARK CURRENT BOAT POSITION", 12, rsy + 5, 1);
        char sline[36];
        snprintf(sline, sizeof(sline), "Used %u/16 slots (LOCK adds NVS+SD)", usedCnt);
        _strip.setTextColor(pal.muted, sel ? pal.primaryBg : pal.surface);
        _strip.drawString(sline, 12, rsy + 20, 1);
      } else {
        const uint8_t slot = usedIdx[row - 1];
        const WaypointSlot* wp = gMarineFeatures.waypointAt(slot);
        if (!wp) continue;
        const bool act = (gMarineFeatures.activeWaypointIndex() == static_cast<int8_t>(slot));
        const double dM = NavMath::haversineDistanceMeters(gps.latitude, gps.longitude, wp->lat, wp->lon);
        const float brg = NavMath::computeTrueBearingDeg(gps.latitude, gps.longitude, wp->lat, wp->lon);
        char dbuf[14], l1[36], l2[36];
        formatDist(dM, st.unitsNm, dbuf, sizeof(dbuf));
        snprintf(l1, sizeof(l1), "%s%s", wp->name, act ? " [ACTIVE TGT]" : "");
        snprintf(l2, sizeof(l2), "%.3fN %.3fE | %s %03dT", wp->lat, wp->lon, dbuf, (int)lroundf(brg));
        _strip.setTextColor(act ? pal.success : pal.text, sel ? pal.primaryBg : pal.surface);
        _strip.drawString(l1, 12, rsy + 5, 1);
        _strip.setTextColor(pal.muted, sel ? pal.primaryBg : pal.surface);
        _strip.drawString(l2, 12, rsy + 20, 1);
      }
    }
    drawSoftKeyBar(oy, st, pal, "PRV:UP", "NXT:DN", "LCK:ACT", "PGE:CLS");
  } else if ((st.toolsTab % 3) == 1) {
    // Trip Computer + Track Recorder
    const TripStats& tr = gMarineFeatures.trip();
    drawCard(oy, 6, 52, MATSYA_TFT_W - 12, 232, pal, "TRIP COMPUTER & TRACK LOG");
    int16_t cy = 74 - oy;
    if (cy < MATSYA_STRIP_H && cy + 204 > 0) {
      char dbuf[14], t1[34], t2[34], t3[34], t4[34], t5[36];
      formatDist(tr.distanceMeters, st.unitsNm, dbuf, sizeof(dbuf));
      const uint32_t mH = tr.movingSec / 3600UL, mM = (tr.movingSec % 3600UL) / 60UL, mS = tr.movingSec % 60UL;
      const uint32_t tH = tr.totalSec / 3600UL,  tM = (tr.totalSec % 3600UL) / 60UL,  tS = tr.totalSec % 60UL;
      snprintf(t1, sizeof(t1), "Trip Dist : %s", dbuf);
      snprintf(t2, sizeof(t2), "Moving    : %02lu:%02lu:%02lu", mH, mM, mS);
      snprintf(t3, sizeof(t3), "Total Time: %02lu:%02lu:%02lu", tH, tM, tS);
      snprintf(t4, sizeof(t4), "Max %.1fkt | Avg %.1fkt", tr.maxSogKnots, tr.avgSogKnots);
      snprintf(t5, sizeof(t5), "Track Pts : %u/256 | SD:%s",
               (unsigned)gMarineFeatures.trackCount(), st.sdPresent ? "CSV OK" : "OFFLINE");

      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(pal.primary, pal.surface);
      _strip.drawString(t1, 14, cy + 8, 2);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString(t2, 14, cy + 36, 2);
      _strip.drawString(t3, 14, cy + 62, 2);
      _strip.drawString(t4, 14, cy + 92, 2);
      _strip.setTextColor(pal.muted, pal.surface);
      _strip.drawString(t5, 14, cy + 128, 1);
      _strip.drawString("Hold NEXT switches tab (WPT/TRP/HBR)", 14, cy + 150, 1);
    }
    drawSoftKeyBar(oy, st, pal, "PRV:--", "NXT:TAB", "LCK:RST", "PGE:CLS");
  } else {
    // Landing Centres Assistant (9 Maharashtra Coastal Harbours)
    float nearDistM = 0.0f, nearBrg = 0.0f;
    const size_t nearIdx = gMarineStore.findNearestLandingCentre(gps.latitude, gps.longitude, nearDistM, nearBrg);
    const uint8_t cursor = st.overlayCursor % LANDING_CENTRE_COUNT;
    const uint8_t startRow = (cursor >= 5) ? (cursor - 5) : 0;

    for (uint8_t r = 0; r < 6; ++r) {
      const uint8_t idx = startRow + r;
      if (idx >= LANDING_CENTRE_COUNT) break;
      const int16_t y = 50 + r * 39;
      const int16_t rsy = y - oy;
      if (rsy >= MATSYA_STRIP_H || rsy + 36 <= 0) continue;
      const bool sel = (idx == cursor);
      const bool isNear = (idx == nearIdx);
      const double dM = NavMath::haversineDistanceMeters(
          gps.latitude, gps.longitude, kLandingCentres[idx].lat, kLandingCentres[idx].lon);
      const float brg = NavMath::computeTrueBearingDeg(
          gps.latitude, gps.longitude, kLandingCentres[idx].lat, kLandingCentres[idx].lon);
      char dbuf[14], l1[36], l2[36];
      formatDist(dM, st.unitsNm, dbuf, sizeof(dbuf));
      snprintf(l1, sizeof(l1), "%s%s", kLandingCentres[idx].name, isNear ? " [NEAREST]" : "");
      snprintf(l2, sizeof(l2), "%s | %s | BRG %03dT", kLandingCentres[idx].district, dbuf, (int)lroundf(brg));

      _strip.fillRect(6, rsy, MATSYA_TFT_W - 12, 36, sel ? pal.primaryBg : pal.surface);
      _strip.drawRect(6, rsy, MATSYA_TFT_W - 12, 36, sel ? pal.primary : pal.border);
      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(isNear ? pal.success : pal.text, sel ? pal.primaryBg : pal.surface);
      _strip.drawString(l1, 12, rsy + 5, 1);
      _strip.setTextColor(pal.muted, sel ? pal.primaryBg : pal.surface);
      _strip.drawString(l2, 12, rsy + 20, 1);
    }
    drawSoftKeyBar(oy, st, pal, "PRV:UP", "NXT:DN", "LCK:NAV", "PGE:CLS");
  }
}

void MatsyaChartplotterUI::drawTopbar(int16_t oy,
                                      const MatsyaUiState& st,
                                      const MatsyaPalette& pal,
                                      const GpsFix& gps,
                                      const char* pageName,
                                      const char* badgeText,
                                      uint16_t badgeCol) {
  if (oy >= 24) return;
  _strip.fillRect(0, -oy, MATSYA_TFT_W, 24, pal.topbar);
  _strip.drawFastHLine(0, 23 - oy, MATSYA_TFT_W, pal.border);

  // Garmin Marine Pro rounded navigation badge + Font 2 (16px) high-legibility page title
  _strip.fillRoundRect(4, 4 - oy, 16, 16, 3, pal.primary);
  const uint16_t iconFg = (st.theme == MATSYA_THEME_DARK) ? 0x0042 : 0xFFFF;
  _strip.fillTriangle(12, 6 - oy, 8, 16 - oy, 16, 16 - oy, iconFg);

  _strip.setTextDatum(ML_DATUM);
  _strip.setTextColor(pal.text, pal.topbar);
  _strip.drawString(pageName, 25, 12 - oy, 2);

  // Live GPS fix indicator dot/pill + Context badge (QA faultPreviewMask overrides only when explicitly testing faults)
  const char* bTxt = badgeText ? badgeText : "OK";
  uint16_t bCol = badgeCol;
  if (st.faultPreviewMask != MALERT_NONE) {
    if (st.faultPreviewMask & MALERT_NO_GPS)          { bTxt = "QA:NOGPS"; bCol = pal.danger; }
    else if (st.faultPreviewMask & MALERT_NO_COMPASS) { bTxt = "QA:NOMAG"; bCol = pal.warn; }
    else if (st.faultPreviewMask & MALERT_BAD_BUNDLE) { bTxt = "QA:JSON";  bCol = pal.danger; }
    else if (st.faultPreviewMask & MALERT_NO_WIFI)    { bTxt = "QA:WIFI";  bCol = pal.warn; }
    else if (st.faultPreviewMask & MALERT_NO_SD)      { bTxt = "QA:NOSD";  bCol = pal.warn; }
  }

  int16_t bw = (int16_t)strlen(bTxt) * 6 + 10;
  int16_t bx = MATSYA_TFT_W - bw - 4;

  // Compact GPS status pill to the left of the context badge
  const uint16_t gpsCol = gps.valid ? pal.success : pal.warn;
  char gTxt[8];
  if (gps.valid) snprintf(gTxt, sizeof(gTxt), "G:%u", (unsigned)gps.satellites);
  else           snprintf(gTxt, sizeof(gTxt), "GPS");
  int16_t gw = (int16_t)strlen(gTxt) * 6 + 8;
  int16_t gx = bx - gw - 4;
  if (gx >= 122) {
    _strip.fillRoundRect(gx, 5 - oy, gw, 14, 2, pal.surfaceMuted);
    _strip.drawRoundRect(gx, 5 - oy, gw, 14, 2, gpsCol);
    _strip.setTextDatum(MC_DATUM);
    _strip.setTextColor(gpsCol, pal.surfaceMuted);
    _strip.drawString(gTxt, gx + gw / 2, 12 - oy, 1);
  }

  _strip.fillRoundRect(bx, 5 - oy, bw, 14, 2, bCol);
  _strip.setTextDatum(MC_DATUM);
  const uint16_t bFg = (bCol == pal.primary && st.theme == MATSYA_THEME_DARK) ? 0x0042 : 0xFFFF;
  _strip.setTextColor(bFg, bCol);
  _strip.drawString(bTxt, bx + bw / 2, 12 - oy, 1);
}

void MatsyaChartplotterUI::drawHomeScreen(int16_t oy,
                                          const MatsyaUiState& st,
                                          const MatsyaPalette& pal,
                                          const GpsFix& gps,
                                          const CompassState& compass) {
  const bool isRed = (st.theme == MATSYA_THEME_RED);
  const uint16_t deepBg    = isRed ? 0x0000 : 0x0084; // #061624 deep Arabian Sea
  const uint16_t midBg     = isRed ? 0x1000 : 0x0907; // Subtle center depth glow
  const uint16_t coreBg    = isRed ? 0x1800 : 0x0969;
  const uint16_t cyanCol   = isRed ? 0xF800 : 0x4DDA; // #49B8D5 signature MatsyaAI cyan
  const uint16_t waveCol   = isRed ? 0x4800 : 0x124B;
  const uint16_t fishCol   = isRed ? 0x3800 : 0x128C;
  const uint16_t ctaBg     = isRed ? 0x2000 : 0x0948;
  const uint16_t ctaBorder = isRed ? 0xA800 : 0x6E3B;
  const uint16_t titleCol  = isRed ? 0xF800 : 0xFFFF;
  const uint16_t subCol    = isRed ? 0xA800 : 0x9D9A;

  // 1. Banded deep-ocean gradient backdrop (y = 0..294)
  if (oy < 294) {
    const uint16_t bands[10] = { deepBg, deepBg, midBg, coreBg, coreBg, coreBg, midBg, deepBg, deepBg, deepBg };
    for (int b = 0; b < 10; ++b) {
      const int16_t by = b * 30 - oy;
      const int16_t bh = (b == 9) ? 24 : 30;
      if (by + bh <= 0 || by >= MATSYA_STRIP_H) continue;
      _strip.fillRect(0, by, MATSYA_TFT_W, bh, bands[b]);
    }

    const uint32_t now = millis();
    const float t = static_cast<float>(now) * 0.001f;

    // 2. Subtle animated ocean wave contours (top & lower background)
    for (int16_t x = 0; x < MATSYA_TFT_W; x += 6) {
      const float wx = static_cast<float>(x) * 0.045f;
      const int16_t w1y = 44 + (int16_t)lroundf(sinf(wx + t * 1.1f) * 4.0f) - oy;
      const int16_t w2y = 234 + (int16_t)lroundf(cosf(wx * 0.8f - t * 0.9f) * 4.0f) - oy;
      if (w1y >= 0 && w1y < MATSYA_STRIP_H) _strip.fillRect(x, w1y, 3, 1, waveCol);
      if (w2y >= 0 && w2y < MATSYA_STRIP_H) _strip.fillRect(x, w2y, 4, 1, waveCol);
    }

    // 3. Minimalist swimming fish silhouettes + rising bubbles (matching UnderwaterFishCanvas)
    struct HomeFish { int16_t baseY; float speed; uint8_t size; int8_t dir; float phase; };
    static const HomeFish kFish[5] = {
      { 36,  14.0f, 8,  1, 0.2f },
      { 76,  10.0f, 6, -1, 1.8f },
      { 218, 12.0f, 9,  1, 3.1f },
      { 242, 16.0f, 7, -1, 4.4f },
      { 168,  9.0f, 6,  1, 5.2f }
    };
    for (uint8_t i = 0; i < 5; ++i) {
      const float travel = fmodf(t * kFish[i].speed + kFish[i].phase * 42.0f, 292.0f);
      const int16_t fx = (kFish[i].dir > 0) ? (-26 + (int16_t)travel) : (266 - (int16_t)travel);
      const int16_t fy = kFish[i].baseY + (int16_t)lroundf(sinf(t * 1.6f + kFish[i].phase) * 3.0f) - oy;
      if (fy + 8 <= 0 || fy - 8 >= MATSYA_STRIP_H) continue;
      const int16_t sz = kFish[i].size;
      _strip.fillRoundRect(fx - sz, fy - (sz / 2), sz * 2, sz, sz / 2, fishCol);
      const int16_t tailWag = (int16_t)lroundf(sinf(t * 5.5f + kFish[i].phase) * 2.0f);
      if (kFish[i].dir > 0) {
        _strip.fillTriangle(fx - sz + 1, fy, fx - sz - 5, fy - 4 + tailWag, fx - sz - 5, fy + 4 + tailWag, fishCol);
      } else {
        _strip.fillTriangle(fx + sz - 1, fy, fx + sz + 5, fy - 4 + tailWag, fx + sz + 5, fy + 4 + tailWag, fishCol);
      }
    }

    for (uint8_t b = 0; b < 6; ++b) {
      const int16_t bx = 24 + b * 38 + (int16_t)lroundf(sinf(t * 1.4f + b) * 3.0f);
      const int16_t by = 286 - ((int16_t)(now / (32 + b * 7) + b * 45) % 270) - oy;
      if (by > 6 && by < MATSYA_STRIP_H - 2) {
        _strip.drawPixel(bx, by, waveCol);
      }
    }

    // 4. Geometric MatsyaAI Marine Emblem (matching MatsyaLogo.tsx)
    const int16_t ey = 58 - oy;
    if (ey < MATSYA_STRIP_H && ey + 38 > 0) {
      const int16_t ex = 101;
      _strip.fillRoundRect(ex, ey, 38, 38, 6, ctaBg);
      _strip.drawRoundRect(ex, ey, 38, 38, 6, cyanCol);
      _strip.drawLine(ex + 6, ey + 23, ex + 14, ey + 16, cyanCol);
      _strip.drawLine(ex + 14, ey + 16, ex + 24, ey + 19, cyanCol);
      _strip.drawLine(ex + 24, ey + 19, ex + 32, ey + 13, cyanCol);
      _strip.drawLine(ex + 7, ey + 28, ex + 18, ey + 24, ctaBorder);
      _strip.drawLine(ex + 18, ey + 24, ex + 31, ey + 27, ctaBorder);
      _strip.fillCircle(ex + 21, ey + 15, 2, titleCol);
    }

    // 5. Centered Eyebrow + MATSYA AI Hero Wordmark + Subtitle
    const int16_t eby = 104 - oy;
    if (eby < MATSYA_STRIP_H && eby + 12 > 0) {
      _strip.setTextDatum(MC_DATUM);
      _strip.setTextColor(cyanCol, coreBg);
      _strip.drawString("MARINE INTELLIGENCE", MATSYA_TFT_W / 2, eby + 5, 1);
    }

    const int16_t wy = 122 - oy;
    if (wy < MATSYA_STRIP_H && wy + 28 > 0) {
      const int16_t w1 = _strip.textWidth("MATSYA ", 4);
      const int16_t w2 = _strip.textWidth("AI", 4);
      const int16_t startX = (MATSYA_TFT_W - (w1 + w2)) / 2;
      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(titleCol, coreBg);
      _strip.drawString("MATSYA ", startX, wy, 4);
      _strip.setTextColor(cyanCol, coreBg);
      _strip.drawString("AI", startX + w1, wy, 4);
    }

    const int16_t sby = 154 - oy;
    if (sby < MATSYA_STRIP_H && sby + 12 > 0) {
      _strip.setTextDatum(MC_DATUM);
      _strip.setTextColor(subCol, coreBg);
      _strip.drawString("Maharashtra Coast  |  15.6N - 20.1N", MATSYA_TFT_W / 2, sby + 5, 1);
    }

    // 6. Primary "ENTER PLATFORM >" CTA Button
    const int16_t cty = 180 - oy;
    if (cty < MATSYA_STRIP_H && cty + 32 > 0) {
      _strip.fillRoundRect(30, cty, MATSYA_TFT_W - 60, 32, 6, ctaBg);
      _strip.drawRoundRect(30, cty, MATSYA_TFT_W - 60, 32, 6, ctaBorder);
      _strip.setTextDatum(MC_DATUM);
      _strip.setTextColor(titleCol, ctaBg);
      _strip.drawString("ENTER CHART  >", MATSYA_TFT_W / 2, cty + 16, 2);
    }

    // 7. Compact Hardware Readiness Card (honest live state)
    const int16_t hy = 250 - oy;
    if (hy < MATSYA_STRIP_H && hy + 36 > 0) {
      _strip.fillRoundRect(10, hy, MATSYA_TFT_W - 20, 36, 4, ctaBg);
      _strip.drawRoundRect(10, hy, MATSYA_TFT_W - 20, 36, 4, pal.border);
      char l1[38], l2[38];
      snprintf(l1, sizeof(l1), "GPS:%s  MAG:%s  FLASH:%s",
               gps.valid ? "FIX" : "WAIT",
               compass.sensorReady ? "OK" : "NO",
               st.sdPresent ? "SD+NVS" : "NVS");
      snprintf(l2, sizeof(l2), "%u Cells | %u PFZ | FW v%s",
               (unsigned)gMarineStore.cellCount,
               (unsigned)gMarineStore.pfzCount,
               FIRMWARE_VERSION);
      _strip.setTextDatum(MC_DATUM);
      _strip.setTextColor(cyanCol, ctaBg);
      _strip.drawString(l1, MATSYA_TFT_W / 2, hy + 11, 1);
      _strip.setTextColor(subCol, ctaBg);
      _strip.drawString(l2, MATSYA_TFT_W / 2, hy + 25, 1);
    }
  }

  drawSoftKeyBar(oy, st, pal, "< APPS", "APPS >", "CHART", "APPS");
}

void MatsyaChartplotterUI::drawAppIcon(int16_t cx,
                                       int16_t cy,
                                       uint8_t iconIdx,
                                       uint16_t accent,
                                       uint16_t fg,
                                       uint16_t bg) {
  (void)bg;
  switch (iconIdx % 9) {
    case 0: // Marine Chart: coastline + target crosshair
      _strip.drawRoundRect(cx - 12, cy - 10, 24, 20, 3, accent);
      _strip.drawLine(cx + 3, cy - 9, cx + 6, cy - 2, fg);
      _strip.drawLine(cx + 6, cy - 2, cx + 9, cy + 9, fg);
      _strip.drawCircle(cx - 3, cy + 1, 4, accent);
      _strip.drawFastHLine(cx - 8, cy + 1, 11, accent);
      _strip.drawFastVLine(cx - 3, cy - 4, 11, accent);
      break;
    case 1: // Steer & Compass: rose + north/south diamond needle
      _strip.drawCircle(cx, cy, 11, accent);
      _strip.fillTriangle(cx, cy - 8, cx - 3, cy, cx + 3, cy, fg);
      _strip.drawTriangle(cx, cy + 8, cx - 3, cy, cx + 3, cy, accent);
      break;
    case 2: // AI Fishing Zones: fish silhouette + hotspot frame
      _strip.fillRoundRect(cx - 8, cy - 4, 14, 8, 4, accent);
      _strip.fillTriangle(cx + 5, cy, cx + 11, cy - 5, cx + 11, cy + 5, accent);
      _strip.fillCircle(cx - 4, cy - 1, 1, 0x0000);
      _strip.drawLine(cx - 12, cy - 9, cx - 7, cy - 9, fg);
      _strip.drawLine(cx - 12, cy - 9, cx - 12, cy - 4, fg);
      break;
    case 3: // Sea & Weather: double wave + wind arrow
      for (int16_t dx = -10; dx <= 6; dx += 8) {
        _strip.drawLine(cx + dx, cy + 3, cx + dx + 4, cy - 1, accent);
        _strip.drawLine(cx + dx + 4, cy - 1, cx + dx + 8, cy + 3, accent);
        _strip.drawLine(cx + dx, cy + 8, cx + dx + 4, cy + 4, fg);
        _strip.drawLine(cx + dx + 4, cy + 4, cx + dx + 8, cy + 8, fg);
      }
      _strip.drawFastHLine(cx - 9, cy - 6, 14, fg);
      _strip.fillTriangle(cx + 8, cy - 6, cx + 4, cy - 9, cx + 4, cy - 3, fg);
      break;
    case 4: // SafetyGate Overview: shield + check
      _strip.drawLine(cx, cy - 10, cx - 10, cy - 6, accent);
      _strip.drawLine(cx, cy - 10, cx + 10, cy - 6, accent);
      _strip.drawLine(cx - 10, cy - 6, cx - 8, cy + 3, accent);
      _strip.drawLine(cx + 10, cy - 6, cx + 8, cy + 3, accent);
      _strip.drawLine(cx - 8, cy + 3, cx, cy + 10, accent);
      _strip.drawLine(cx + 8, cy + 3, cx, cy + 10, accent);
      _strip.drawLine(cx - 4, cy, cx - 1, cy + 4, fg);
      _strip.drawLine(cx - 1, cy + 4, cx + 5, cy - 3, fg);
      break;
    case 5: // Mariner Tools: nautical anchor
      _strip.drawCircle(cx, cy - 7, 3, fg);
      _strip.drawFastVLine(cx, cy - 4, 13, accent);
      _strip.drawFastHLine(cx - 5, cy - 1, 11, accent);
      _strip.drawLine(cx - 8, cy + 4, cx, cy + 9, fg);
      _strip.drawLine(cx + 8, cy + 4, cx, cy + 9, fg);
      break;
    case 6: // Harbour Wi-Fi Sync: radio arcs + node
      _strip.fillCircle(cx, cy + 6, 2, fg);
      _strip.drawCircleHelper(cx, cy + 6, 6, 0x03, accent);
      _strip.drawCircleHelper(cx, cy + 6, 11, 0x03, accent);
      _strip.drawFastVLine(cx + 9, cy - 8, 9, fg);
      _strip.fillTriangle(cx + 9, cy + 3, cx + 6, cy - 1, cx + 12, cy - 1, fg);
      break;
    case 7: // Compass Calibration: figure-8 dual loops
      _strip.drawCircle(cx - 5, cy, 5, accent);
      _strip.drawCircle(cx + 5, cy, 5, fg);
      _strip.fillCircle(cx, cy, 2, accent);
      break;
    case 8:
    default: // Layers & System Settings: 3 instrument sliders
      for (int r = -1; r <= 1; ++r) {
        int16_t ry = cy + r * 6;
        _strip.drawFastHLine(cx - 10, ry, 21, accent);
        int16_t kx = cx + ((r == 0) ? 4 : -4);
        _strip.fillRect(kx - 2, ry - 2, 5, 5, fg);
      }
      break;
  }
}

void MatsyaChartplotterUI::drawAppGridScreen(int16_t oy,
                                             const MatsyaUiState& st,
                                             const MatsyaPalette& pal,
                                             const MarineBundle& bundle,
                                             const GpsFix& gps,
                                             const CompassState& compass) {
  char posBadge[10];
  const uint8_t sel = st.appGridCursor % 9;
  snprintf(posBadge, sizeof(posBadge), "%u / 9", (unsigned)(sel + 1));
  drawTopbar(oy, st, pal, gps, "Apps Menu", posBadge, pal.primary);

  static const char* const kAppTitles[9] = {
    "Chart", "Steer", "AI Zones",
    "Weather", "Safety", "Tools",
    "Sync", "Calibrate", "Settings"
  };

  const SeaConditions& c = bundle.conditions;
  const bool hasWx = c.hasLiveWave || c.hasLiveWind || c.hasLiveSst || c.hasCachedSnapshot || bundle.fromNvs || bundle.fromSd;
  char subs[9][14];
  snprintf(subs[0], 14, "Z%u Map", (unsigned)(st.chartZoomIdx + 1));
  snprintf(subs[1], 14, "%03d T", (int)lroundf(compass.trueHeading));
  snprintf(subs[2], 14, "%u High", (unsigned)gMarineStore.highCellCount());
  if (hasWx) snprintf(subs[3], 14, "%.1fm %.0fkt", c.waveHeightM, c.windSpeedKnots);
  else       snprintf(subs[3], 14, "No WX");
  const uint8_t actAlerts = gSafetyGate.activeCount();
  if (actAlerts == 0) snprintf(subs[4], 14, "CLEAR");
  else                snprintf(subs[4], 14, "%u Alert", (unsigned)actAlerts);
  snprintf(subs[5], 14, "%u Wpts", (unsigned)gMarineFeatures.usedWaypointCount());
  snprintf(subs[6], 14, bundle.fromWifi ? "LIVE" : (bundle.fromNvs ? "NVS OK" : (bundle.fromSd ? "SD OK" : "CACHED")));
  snprintf(subs[7], 14, compass.calibrated ? "CAL OK" : "10s 8-FIG");
  snprintf(subs[8], 14, "20 Opts");

  for (uint8_t i = 0; i < 9; ++i) {
    const int16_t col = i % 3;
    const int16_t row = i / 3;
    const int16_t x = 5 + col * 78;
    const int16_t y = 28 + row * 88;
    const int16_t sy = y - oy;
    if (sy >= MATSYA_STRIP_H || sy + 84 <= 0) continue;

    const bool active = (i == sel);
    const uint16_t cardBg = active ? pal.surfaceMuted : pal.surface;
    const uint16_t borderCol = active ? pal.primary : pal.border;

    _strip.fillRoundRect(x, sy, 74, 84, 6, cardBg);
    _strip.drawRoundRect(x, sy, 74, 84, 6, borderCol);
    if (active) {
      _strip.drawRoundRect(x + 1, sy + 1, 72, 82, 5, pal.primary);
      _strip.fillRoundRect(x + 16, sy + 2, 42, 3, 1, pal.primary);
    }

    drawAppIcon(x + 37, sy + 24, i, pal.primary, pal.text, cardBg);

    _strip.setTextDatum(MC_DATUM);
    _strip.setTextColor(active ? pal.text : pal.text, cardBg);
    _strip.drawString(kAppTitles[i], x + 37, sy + 53, 2);

    uint16_t subCol = active ? pal.primary : pal.muted;
    if (i == 4) subCol = (actAlerts > 0) ? pal.warn : pal.success;
    _strip.setTextColor(subCol, cardBg);
    _strip.drawString(subs[i], x + 37, sy + 72, 1);
  }

  drawSoftKeyBar(oy, st, pal, "< TILE", "TILE >", "OPEN", "CHART");
}

void MatsyaChartplotterUI::drawOverviewScreen(int16_t oy,
                                              const MatsyaUiState& st,
                                              const MatsyaPalette& pal,
                                              const MarineBundle& bundle,
                                              const GpsFix& gps) {
  const SeaConditions& c = bundle.conditions;
  const bool safeOk = (strcmp(c.safetyStatus, "SAFE_CONFIRMED") == 0);
  const bool severe = (strcmp(c.safetyStatus, "SEVERE") == 0 || strcmp(c.safetyStatus, "WARNING") == 0);
  uint16_t gateCol = safeOk ? pal.success : (severe ? pal.danger : pal.warn);
  drawTopbar(oy, st, pal, gps, "Overview", c.safetyStatus, gateCol);

  // Top Safety Callout Card (honest SafetyGate status & advisory provenance)
  int16_t sy = 28 - oy;
  if (sy < MATSYA_STRIP_H && sy + 30 > 0) {
    uint16_t bgCol = safeOk ? pal.successBg : pal.surfaceMuted;
    char sTitle[40], sSub[42];
    if (safeOk)      snprintf(sTitle, sizeof(sTitle), "SafetyGate: SAFE_CONFIRMED");
    else if (severe) snprintf(sTitle, sizeof(sTitle), "SafetyGate: %s ALERT", c.safetyStatus);
    else             snprintf(sTitle, sizeof(sTitle), "SafetyGate: NO LIVE ADVISORY");
    snprintf(sSub, sizeof(sSub), "Src: %s (Indep of ML)", c.advisorySource);

    _strip.fillRect(6, sy, MATSYA_TFT_W - 12, 28, bgCol);
    _strip.drawRect(6, sy, MATSYA_TFT_W - 12, 28, gateCol);
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(gateCol, bgCol);
    _strip.drawString(sTitle, 12, sy + 5, 1);
    _strip.setTextColor(pal.muted, bgCol);
    _strip.drawString(sSub, 12, sy + 16, 1);
  }

  // 2x2 Dynamic KPI Cards
  const bool hasWx = c.hasLiveWave || c.hasLiveWind || c.hasCachedSnapshot || bundle.fromNvs || bundle.fromSd;
  const char* const kpiTitle[4] = { "HIGH CELLS", "INCOIS PFZ", "WAVE HT", "DATA STATE" };
  char kpiVal[4][18];
  snprintf(kpiVal[0], 18, "%u / %u", (unsigned)gMarineStore.highCellCount(), (unsigned)gMarineStore.cellCount);
  snprintf(kpiVal[1], 18, "%u pts",  (unsigned)gMarineStore.pfzCount);
  if (hasWx) snprintf(kpiVal[2], 18, "%.2f m", c.waveHeightM);
  else       snprintf(kpiVal[2], 18, "N/A");
  if (!c.isStale && bundle.fromWifi) snprintf(kpiVal[3], 18, "LIVE");
  else if (bundle.fromNvs)           snprintf(kpiVal[3], 18, "NVS SYNC");
  else if (bundle.fromSd)            snprintf(kpiVal[3], 18, "SD CACHE");
  else if (c.hasCachedSnapshot)      snprintf(kpiVal[3], 18, "CACHED");
  else                               snprintf(kpiVal[3], 18, "OFFLINE");

  for (int k = 0; k < 4; ++k) {
    int16_t kx = (k % 2 == 0) ? 6 : 122;
    int16_t ky = 62 + (k / 2) * 48 - oy;
    if (ky >= MATSYA_STRIP_H || ky + 44 <= 0) continue;
    _strip.fillRoundRect(kx, ky, 112, 44, 4, pal.surface);
    _strip.drawRoundRect(kx, ky, 112, 44, 4, pal.border);
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(kpiTitle[k], kx + 8, ky + 5, 1);
    _strip.setTextColor((k == 3 && !c.isStale && bundle.fromWifi) ? pal.success : pal.text, pal.surface);
    _strip.drawString(kpiVal[k], kx + 8, ky + 19, 2);
  }

  // Honest District Wave & Wind Summary Card (with visual mini wave bar)
  int16_t cy = 162 - oy;
  if (cy < MATSYA_STRIP_H && cy + 130 > 0) {
    _strip.fillRoundRect(6, cy, MATSYA_TFT_W - 12, 128, 4, pal.surface);
    _strip.drawRoundRect(6, cy, MATSYA_TFT_W - 12, 128, 4, pal.border);
    _strip.fillRect(7, cy + 1, MATSYA_TFT_W - 14, 19, pal.surfaceMuted);
    _strip.setTextDatum(ML_DATUM);
    _strip.setTextColor(pal.text, pal.surfaceMuted);
    _strip.drawString(c.isStale ? "Districts [CACHED]" : "Districts [LIVE]", 12, cy + 10, 1);

    const char* const fallbackNames[5] = { "Palghar", "Mumbai", "Raigad", "Ratnagiri", "Sindhudurg" };
    for (int d = 0; d < 5; ++d) {
      int16_t dRowY = cy + 22 + d * 21;
      const DistrictCondition& dc = c.districts[d];
      const char* dName = dc.name[0] ? dc.name : fallbackNames[d];
      const uint16_t barCol = dc.valid ? ((dc.waveM >= st.cfgMaxWaveM) ? pal.danger : ((dc.waveM >= st.cfgMaxWaveM * 0.65f) ? pal.warn : pal.success)) : pal.muted;
      _strip.fillCircle(14, dRowY + 9, 3, barCol);
      _strip.setTextDatum(ML_DATUM);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString(dName, 22, dRowY + 9, 1);
      if (dc.valid) {
        int16_t barW = (int16_t)lroundf(dc.waveM * 26.0f);
        if (barW < 6) barW = 6;
        if (barW > 56) barW = 56;
        _strip.fillRect(88, dRowY + 5, barW, 8, barCol);
      }
      char cb[20];
      if (dc.valid) {
        snprintf(cb, sizeof(cb), "%.1fm %.0fkm", dc.waveM, dc.windKmh);
        _strip.setTextColor(pal.text, pal.surface);
      } else {
        snprintf(cb, sizeof(cb), "N/A");
        _strip.setTextColor(pal.muted, pal.surface);
      }
      _strip.setTextDatum(MR_DATUM);
      _strip.drawString(cb, MATSYA_TFT_W - 12, dRowY + 9, 1);
    }
  }

  drawSoftKeyBar(oy, st, pal, "< WX", "ZONES >", "CHART", "APPS");
}

void MatsyaChartplotterUI::drawChartTelemetryStrip(int16_t oy,
                                                   const MatsyaUiState& st,
                                                   const MatsyaPalette& pal,
                                                   const MarineBundle& bundle,
                                                   const GpsFix& gps) {
  const int16_t sy = 24 - oy;
  if (sy >= MATSYA_STRIP_H || sy + 26 <= 0) return;

  _strip.fillRect(0, sy, MATSYA_TFT_W, 26, pal.surface);
  _strip.drawFastHLine(0, sy + 25, MATSYA_TFT_W, pal.border);

  const SeaConditions& c = bundle.conditions;
  const bool hasWx = c.hasLiveWave || c.hasLiveWind || c.hasLiveSst || c.hasCachedSnapshot || bundle.fromNvs || bundle.fromSd;

  char topLbl[4][12];
  char valLbl[4][12];
  uint16_t valCol[4] = { pal.text, pal.text, pal.text, pal.text };

  // Col 0: Wind speed + direction
  snprintf(topLbl[0], 12, "WND %s", hasWx ? c.windDir : "--");
  if (hasWx) {
    if (st.speedKmh) snprintf(valLbl[0], 12, "%.0fkm", c.windSpeedKnots * KNOTS_TO_KMH);
    else             snprintf(valLbl[0], 12, "%.1fkt", c.windSpeedKnots);
    if (c.windSpeedKnots >= st.cfgMaxWindKnots) valCol[0] = pal.danger;
  } else {
    snprintf(valLbl[0], 12, "--");
    valCol[0] = pal.muted;
  }

  // Col 1: Wave height + period
  if (hasWx && c.wavePeriodS > 0.1f) snprintf(topLbl[1], 12, "WAV %.0fs", c.wavePeriodS);
  else                               snprintf(topLbl[1], 12, "WAVE");
  if (hasWx) {
    snprintf(valLbl[1], 12, "%.2fm", c.waveHeightM);
    if (c.waveHeightM >= st.cfgMaxWaveM) valCol[1] = pal.danger;
  } else {
    snprintf(valLbl[1], 12, "--");
    valCol[1] = pal.muted;
  }

  // Col 2: Sea Surface Temp + Thermal Front indicator
  snprintf(topLbl[2], 12, (hasWx && c.thermalFront) ? "SST FRT" : "SST");
  if (hasWx && c.sstC > 1.0f) {
    snprintf(valLbl[2], 12, "%.1fC", c.sstC);
    valCol[2] = c.thermalFront ? pal.primary : pal.text;
  } else {
    snprintf(valLbl[2], 12, "--");
    valCol[2] = pal.muted;
  }

  // Col 3: Vessel Speed Over Ground (SOG)
  snprintf(topLbl[3], 12, gps.valid ? "SOG FIX" : "SOG");
  if (st.speedKmh) snprintf(valLbl[3], 12, "%.1fkm", gps.sogKnots * KNOTS_TO_KMH);
  else             snprintf(valLbl[3], 12, "%.1fkt", gps.sogKnots);
  valCol[3] = gps.valid ? pal.success : pal.text;

  for (int i = 0; i < 4; ++i) {
    const int16_t cx = i * 60;
    if (i > 0) _strip.drawFastVLine(cx, sy + 3, 20, pal.border);
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor((i == 2 && hasWx && c.thermalFront) ? pal.primary : pal.muted, pal.surface);
    _strip.drawString(topLbl[i], cx + 4, sy + 2, 1);
    _strip.setTextColor(valCol[i], pal.surface);
    _strip.drawString(valLbl[i], cx + 4, sy + 10, 2);
  }
}

void MatsyaChartplotterUI::drawMarineChartScreen(int16_t oy,
                                                 const MatsyaUiState& st,
                                                 const MatsyaPalette& pal,
                                                 const MarineBundle& bundle,
                                                 const GpsFix& gps,
                                                 const CompassState& compass,
                                                 const NavSolution& nav) {
  const SeaConditions& c = bundle.conditions;
  const char* srcTag = (!c.isStale && bundle.fromWifi) ? "LIVE"
                     : (bundle.fromNvs ? "NVS" : (bundle.fromSd ? "SD" : "CACHE"));
  char mapBadge[16];
  if (st.panMode) snprintf(mapBadge, sizeof(mapBadge), "PAN Z%u", (unsigned)(st.chartZoomIdx + 1));
  else            snprintf(mapBadge, sizeof(mapBadge), "Z%u %s", (unsigned)(st.chartZoomIdx + 1), srcTag);
  drawTopbar(oy, st, pal, gps, "Chart", mapBadge, st.panMode ? pal.warn : pal.primary);

  // Garmin Marine Pro 26px Top Weather & Vessel Telemetry Strip (y = 24..50)
  drawChartTelemetryStrip(oy, st, pal, bundle, gps);

  const int16_t ry = 50, rw = MATSYA_TFT_W, rh = 202; // Map occupies y = 50..252
  ChartBounds b = boundsForZoom(st);

  if (oy < ry + rh && oy + MATSYA_STRIP_H > ry) {
    const int16_t minSy = (ry - oy > 0) ? (ry - oy) : 0;
    const int16_t maxSy = ((ry + rh - oy) < MATSYA_STRIP_H) ? (ry + rh - oy) : MATSYA_STRIP_H;

    // 1. Optional SD raster basemap or shaded deep-sea bathymetry + real coastline
    const bool drewTile = gMarineStore.tryDrawSdBasemapTile(
        _strip, oy, ry, rw, rh, b.minLat, b.maxLat, b.minLon, b.maxLon, st.chartZoomIdx, st.sdPresent);
    if (!drewTile) {
      _strip.fillRect(0, ry - oy, rw, rh, pal.ocean);

      // 1a. Shaded Bathymetry Shelf Bands (100m, 50m, 20m, 10m west of coast)
      if (st.showBathy) {
        static const float bLonShift[4] = { 0.85f, 0.54f, 0.28f, 0.13f };
        const uint16_t darkFills[4]  = { 0x00C6, 0x0149, 0x01EC, 0x02AF };
        const uint16_t dayFills[4]   = { 0xBEFE, 0xB6BD, 0xAEDB, 0xD75F };
        const uint16_t redFills[4]   = { 0x0800, 0x1000, 0x1800, 0x2000 };
        const uint16_t darkStroke[4] = { 0x1A7B, 0x03B5, 0x055A, 0xC945 };
        const uint16_t dayStroke[4]  = { 0x1A7B, 0x0439, 0xDBAE, 0xD945 };
        const uint16_t redStroke[4]  = { 0x5000, 0x7000, 0x9000, 0xC000 };
        const uint16_t* bFills  = (st.theme == MATSYA_THEME_DARK) ? darkFills
                                : ((st.theme == MATSYA_THEME_RED) ? redFills : dayFills);
        const uint16_t* bStroke = (st.theme == MATSYA_THEME_DARK) ? darkStroke
                                : ((st.theme == MATSYA_THEME_RED) ? redStroke : dayStroke);

        for (int c = 0; c < 4; ++c) {
          for (uint8_t i = 0; i + 1 < MAHA_COAST_N; ++i) {
            int16_t x0 = lonToX(kMahaCoast[i].lon - bLonShift[c], b, rw);
            int16_t y0 = latToY(kMahaCoast[i].lat, b, ry, rh) - oy;
            int16_t x1 = lonToX(kMahaCoast[i + 1].lon - bLonShift[c], b, rw);
            int16_t y1 = latToY(kMahaCoast[i + 1].lat, b, ry, rh) - oy;
            _strip.fillTriangle(x0, y0, x1, y1, rw + 4, y0, bFills[c]);
            _strip.fillTriangle(x1, y1, rw + 4, y0, rw + 4, y1, bFills[c]);
            if (c >= 2) drawDashedSeg(_strip, 0, x0, y0, x1, y1, bStroke[c]);
            else        _strip.drawLine(x0, y0, x1, y1, bStroke[c]);
          }
        }

        // Depth contour labels & ARABIAN SEA label
        const char* const dLabels[4] = { "100m", "50m", "20m", "10m" };
        _strip.setTextDatum(MC_DATUM);
        for (int c = 0; c < 4; ++c) {
          const uint8_t vIdx = (c % 2 == 0) ? 26 : 37;
          int16_t lx = lonToX(kMahaCoast[vIdx].lon - bLonShift[c], b, rw);
          int16_t ly = latToY(kMahaCoast[vIdx].lat, b, ry, rh) - oy;
          if (lx > 12 && lx < rw - 14 && ly > minSy + 8 && ly < maxSy - 8) {
            _strip.setTextColor(pal.muted, bFills[c]);
            _strip.drawString(dLabels[c], lx, ly, 1);
          }
        }
        int16_t ax = lonToX(71.45f, b, rw);
        int16_t ay = latToY(17.75f, b, ry, rh) - oy;
        if (ax > 25 && ax < rw - 35 && ay > minSy + 10 && ay < maxSy - 10) {
          _strip.setTextColor(pal.muted, pal.ocean);
          _strip.drawString("ARABIAN SEA", ax, ay, 1);
        }
      }

      // 1b. Landmass Fill (east of 51-vertex coastline) + Sahyadri Ridge + Islands + 2px Coastline
      for (uint8_t i = 0; i + 1 < MAHA_COAST_N; ++i) {
        int16_t x0 = lonToX(kMahaCoast[i].lon, b, rw);
        int16_t y0 = latToY(kMahaCoast[i].lat, b, ry, rh) - oy;
        int16_t x1 = lonToX(kMahaCoast[i + 1].lon, b, rw);
        int16_t y1 = latToY(kMahaCoast[i + 1].lat, b, ry, rh) - oy;
        _strip.fillTriangle(x0, y0, x1, y1, rw + 4, y0, pal.land);
        _strip.fillTriangle(x1, y1, rw + 4, y0, rw + 4, y1, pal.land);
      }

      for (uint8_t i = 0; i + 1 < SAHYADRI_N; ++i) {
        int16_t x0 = lonToX(kSahyadriRidge[i].lon, b, rw);
        int16_t y0 = latToY(kSahyadriRidge[i].lat, b, ry, rh) - oy;
        int16_t x1 = lonToX(kSahyadriRidge[i + 1].lon, b, rw);
        int16_t y1 = latToY(kSahyadriRidge[i + 1].lat, b, ry, rh) - oy;
        drawDashedSeg(_strip, 0, x0, y0, x1, y1, pal.border);
      }

      for (uint8_t i = 0; i < COAST_ISLAND_N; ++i) {
        int16_t ix = lonToX(kCoastIslands[i].lon, b, rw);
        int16_t iy = latToY(kCoastIslands[i].lat, b, ry, rh) - oy;
        if (ix > 1 && ix < rw - 1 && iy > minSy + 2 && iy < maxSy - 2) {
          _strip.fillCircle(ix, iy, 2, pal.land);
          _strip.drawCircle(ix, iy, 2, pal.coast);
        }
      }

      for (uint8_t i = 0; i + 1 < MAHA_COAST_N; ++i) {
        int16_t x0 = lonToX(kMahaCoast[i].lon, b, rw);
        int16_t y0 = latToY(kMahaCoast[i].lat, b, ry, rh) - oy;
        int16_t x1 = lonToX(kMahaCoast[i + 1].lon, b, rw);
        int16_t y1 = latToY(kMahaCoast[i + 1].lat, b, ry, rh) - oy;
        _strip.drawLine(x0, y0, x1, y1, pal.coast);
        _strip.drawLine(x0 + 1, y0, x1 + 1, y1, pal.coast);
      }
    }

    // 1c. Subtle Dotted Nautical Graticule (never blocks ocean or shoreline)
    const float gridStep = (st.chartZoomIdx == 0) ? 1.0f : ((st.chartZoomIdx == 1) ? 0.5f : 0.25f);
    for (float latG = floorf(b.minLat / gridStep) * gridStep; latG <= b.maxLat; latG += gridStep) {
      int16_t gyLine = latToY(latG, b, ry, rh) - oy;
      if (gyLine <= minSy + 2 || gyLine >= maxSy - 2) continue;
      for (int16_t dx = 2; dx < rw; dx += 5) {
        _strip.drawPixel(dx, gyLine, pal.gridEmpty);
      }
      if (st.chartZoomIdx == 0 || fmodf(fabsf(latG), 1.0f) < 0.05f) {
        char lbl[8];
        snprintf(lbl, sizeof(lbl), "%dN", (int)lroundf(latG));
        _strip.setTextDatum(TL_DATUM);
        _strip.setTextColor(pal.muted, pal.ocean);
        _strip.drawString(lbl, 3, gyLine - 9, 1);
      }
    }
    for (float lonG = floorf(b.minLon / gridStep) * gridStep; lonG <= b.maxLon; lonG += gridStep) {
      int16_t gxLine = lonToX(lonG, b, rw);
      if (gxLine <= 3 || gxLine >= rw - 3) continue;
      for (int16_t dy = minSy; dy < maxSy; dy += 5) {
        _strip.drawPixel(gxLine, dy, pal.gridEmpty);
      }
      if (maxSy == (ry + rh - oy) && (st.chartZoomIdx == 0 || fmodf(fabsf(lonG), 1.0f) < 0.05f)) {
        char lbl[8];
        snprintf(lbl, sizeof(lbl), "%dE", (int)lroundf(lonG));
        _strip.setTextDatum(BC_DATUM);
        _strip.setTextColor(pal.muted, pal.ocean);
        _strip.drawString(lbl, gxLine, (ry + rh - oy) - 2, 1);
      }
    }

    // 2. Coastal Towns & Harbours on Land
    struct ShoreCity { const char* name; float lat; float lon; bool major; };
    static const ShoreCity kCities[10] = {
      { "Dahanu",    19.97f, 72.76f, false },
      { "Vasai",     19.36f, 72.84f, false },
      { "MUMBAI",    19.06f, 72.90f, true  },
      { "Alibaug",   18.65f, 72.92f, false },
      { "Murud",     18.32f, 73.01f, false },
      { "Harnai",    17.81f, 73.13f, false },
      { "Ratnagiri", 16.99f, 73.32f, true  },
      { "Vijaydurg", 16.56f, 73.36f, false },
      { "Malvan",    16.06f, 73.50f, true  },
      { "Vengurla",  15.86f, 73.65f, false }
    };
    _strip.setTextDatum(ML_DATUM);
    int16_t lastLabelY = -100;
    for (int ci = 0; ci < 10; ++ci) {
      if (st.chartZoomIdx == 0 && !kCities[ci].major && (ci == 1 || ci == 4 || ci == 7)) continue;
      int16_t cxL = lonToX(kCities[ci].lon, b, rw) + 4;
      int16_t cyL = latToY(kCities[ci].lat, b, ry, rh) - oy;
      if (cxL <= 4 || cxL >= rw - 42 || cyL <= minSy + 6 || cyL >= maxSy - 6) continue;
      if (abs(cyL - lastLabelY) < 11) continue;
      lastLabelY = cyL;
      _strip.fillCircle(cxL - 3, cyL, 1, pal.coast);
      _strip.setTextColor(kCities[ci].major ? pal.text : pal.muted, pal.land);
      _strip.drawString(kCities[ci].name, cxL, cyL, 1);
    }

    // 4. Malvan Marine Protected Area polygon (purple outline)
    if (st.showMpa) {
      int16_t mx = lonToX(73.45f, b, rw);
      int16_t my = latToY(16.06f, b, ry, rh) - oy;
      if (mx > -20 && mx < rw + 20 && my > ry - oy - 20 && my < ry + rh - oy + 20) {
        _strip.drawRect(mx - 10, my - 8, 16, 16, pal.mpaPurple);
        _strip.drawRect(mx - 9, my - 7, 14, 14, pal.mpaPurple);
      }
    }

    // 5. Transparent Phase 4 Fishing Activity Overlay (diagonal hatch & corner brackets; ocean stays visible)
    const uint8_t cellCnt = gMarineStore.cellCount ? gMarineStore.cellCount : 1;
    if (st.showGrid) {
      for (uint8_t i = 0; i < gMarineStore.cellCount; ++i) {
        const RuntimePhase4Cell& cell = gMarineStore.cells[i];
        int16_t x0 = lonToX(cell.lon - 0.125f, b, rw);
        int16_t x1 = lonToX(cell.lon + 0.125f, b, rw);
        int16_t y0 = latToY(cell.lat + 0.125f, b, ry, rh) - oy;
        int16_t y1 = latToY(cell.lat - 0.125f, b, ry, rh) - oy;
        int16_t w = (x1 - x0 > 2) ? (x1 - x0) : 3;
        int16_t h = (y1 - y0 > 2) ? (y1 - y0) : 3;
        if (x1 <= 0 || x0 >= rw || y1 <= minSy || y0 >= maxSy) continue;

        if (cell.tier == 3) {
          // High probability: bright cyan/green outline + airy 5px diagonal hatch
          _strip.drawRect(x0, y0, w, h, pal.gridHigh);
          const int16_t maxD = (w + h);
          for (int16_t d = 3; d < maxD; d += 5) {
            int16_t hx0 = x0 + ((d < h) ? 0 : (d - h));
            int16_t hy0 = y0 + ((d < h) ? d : h);
            int16_t hx1 = x0 + ((d < w) ? d : w);
            int16_t hy1 = y0 + ((d < w) ? 0 : (d - w));
            _strip.drawLine(hx0, hy0, hx1, hy1, pal.gridHigh);
          }
        } else if (cell.tier == 2) {
          // Moderate: subtle outline + center dot
          _strip.drawRect(x0, y0, w, h, pal.gridMod);
          _strip.drawPixel(x0 + w / 2, y0 + h / 2, pal.gridMod);
        } else if (cell.tier == 1) {
          // Low: faint corner ticks only
          _strip.drawPixel(x0, y0, pal.gridLow);
          _strip.drawPixel(x0 + w - 1, y0, pal.gridLow);
          _strip.drawPixel(x0, y0 + h - 1, pal.gridLow);
          _strip.drawPixel(x0 + w - 1, y0 + h - 1, pal.gridLow);
        }
      }
    }

    // 6. Highlight Selected Grid Cell + Bearing Line from GPS Location
    const RuntimePhase4Cell& sel = gMarineStore.cells[st.selectedCellIdx % cellCnt];
    int16_t sx0 = lonToX(sel.lon - 0.125f, b, rw);
    int16_t sx1 = lonToX(sel.lon + 0.125f, b, rw);
    int16_t sy0 = latToY(sel.lat + 0.125f, b, ry, rh) - oy;
    int16_t sy1 = latToY(sel.lat - 0.125f, b, ry, rh) - oy;
    int16_t scx = (sx0 + sx1) / 2;
    int16_t scy = (sy0 + sy1) / 2;

    int16_t gx = lonToX((float)gps.longitude, b, rw);
    int16_t gy = latToY((float)gps.latitude, b, ry, rh) - oy;
    if (st.targetLocked) {
      drawDashedSeg(_strip, 0, gx, gy, scx, scy, pal.primary);
    }
    _strip.drawRect(sx0 - 1, sy0 - 1, (sx1 - sx0) + 2, (sy1 - sy0) + 2, 0xFFE0);
    _strip.drawRect(sx0, sy0, sx1 - sx0, sy1 - sy0, pal.text);

    // 7. Official INCOIS PFZ markers
    if (st.showPfz) {
      for (uint8_t i = 0; i < gMarineStore.pfzCount; ++i) {
        int16_t px = lonToX(gMarineStore.pfzPoints[i].lon, b, rw);
        int16_t py = latToY(gMarineStore.pfzPoints[i].lat, b, ry, rh) - oy;
        if (px < 2 || px > rw - 2 || py < ry - oy + 2 || py > ry + rh - oy - 2) continue;
        _strip.fillCircle(px, py, 3, pal.pfzDot);
        _strip.drawCircle(px, py, 4, 0xFFFF);
      }
    }

    // 8. Landing Centres
    if (st.showLanding) {
      for (uint8_t i = 0; i < LANDING_CENTRE_COUNT; ++i) {
        int16_t lx = lonToX(kLandingCentres[i].lon, b, rw);
        int16_t ly = latToY(kLandingCentres[i].lat, b, ry, rh) - oy;
        if (lx < 2 || lx > rw - 2 || ly < ry - oy + 2 || ly > ry + rh - oy - 2) continue;
        _strip.fillRect(lx - 3, ly - 3, 6, 6, 0xFFFF);
        _strip.fillRect(lx - 2, ly - 2, 4, 4, pal.text);
      }
    }

    // 8b. Breadcrumb Track History (up to 256 recorded fixes)
    if (st.showTrack && gMarineFeatures.trackCount() >= 2) {
      const size_t tCnt = gMarineFeatures.trackCount();
      for (size_t i = 1; i < tCnt; ++i) {
        const TrackPoint* p0 = gMarineFeatures.trackAt(i - 1);
        const TrackPoint* p1 = gMarineFeatures.trackAt(i);
        if (!p0 || !p1) continue;
        int16_t x0 = lonToX(p0->lon, b, rw);
        int16_t y0 = latToY(p0->lat, b, ry, rh) - oy;
        int16_t x1 = lonToX(p1->lon, b, rw);
        int16_t y1 = latToY(p1->lat, b, ry, rh) - oy;
        _strip.drawLine(x0, y0, x1, y1, pal.warn);
      }
    }

    // 8c. Saved Waypoints (up to 16 slots)
    if (st.showWaypoints) {
      const int8_t actWpt = gMarineFeatures.activeWaypointIndex();
      for (uint8_t i = 0; i < MAX_WAYPOINTS; ++i) {
        const WaypointSlot* wp = gMarineFeatures.waypointAt(i);
        if (!wp) continue;
        int16_t wx = lonToX((float)wp->lon, b, rw);
        int16_t wy = latToY((float)wp->lat, b, ry, rh) - oy;
        if (wx < 2 || wx > rw - 2 || wy < ry - oy + 2 || wy > ry + rh - oy - 2) continue;
        const uint16_t wCol = (static_cast<int8_t>(i) == actWpt) ? pal.warn : pal.primary;
        _strip.fillTriangle(wx, wy - 4, wx - 3, wy + 2, wx + 3, wy + 2, wCol);
        _strip.drawTriangle(wx, wy - 4, wx - 3, wy + 2, wx + 3, wy + 2, 0xFFFF);
      }
    }

    // 8d. Anchor Watch Swing Circle + Active MOB Marker
    if (gMarineFeatures.anchor().active) {
      const AnchorWatchState& aw = gMarineFeatures.anchor();
      int16_t ax = lonToX((float)aw.anchorLon, b, rw);
      int16_t ay = latToY((float)aw.anchorLat, b, ry, rh) - oy;
      const float mPerLonPx = ((b.maxLon - b.minLon) * 105000.0f) / (float)rw;
      int16_t rPx = (int16_t)lroundf(aw.radiusM / ((mPerLonPx > 1.0f) ? mPerLonPx : 1.0f));
      if (rPx < 6) rPx = 6;
      if (rPx > 72) rPx = 72;
      if (ax + rPx > 0 && ax - rPx < rw && ay + rPx > ry - oy && ay - rPx < ry + rh - oy) {
        _strip.drawCircle(ax, ay, rPx, aw.dragging ? pal.danger : pal.success);
        _strip.fillCircle(ax, ay, 2, aw.dragging ? pal.danger : pal.success);
      }
    }

    if (gMarineFeatures.mob().active) {
      const MobState& mb = gMarineFeatures.mob();
      int16_t mx = lonToX((float)mb.lon, b, rw);
      int16_t my = latToY((float)mb.lat, b, ry, rh) - oy;
      if (mx >= -10 && mx <= rw + 10 && my >= ry - oy - 10 && my <= ry + rh - oy + 10) {
        drawDashedSeg(_strip, 0, gx, gy, mx, my, pal.danger);
        _strip.drawCircle(mx, my, 8, pal.danger);
        _strip.fillCircle(mx, my, 4, pal.danger);
        _strip.drawCircle(mx, my, 5, 0xFFFF);
      }
    }

    // 9. Vessel Directional Garmin-Style Chevron + Heading Extension
    if (st.showBoat && gx > 0 && gx < rw && gy > minSy && gy < maxSy) {
      const float hr = (compass.trueHeading - 90.0f) * 0.01745329f;
      const float hl = (compass.trueHeading + 135.0f - 90.0f) * 0.01745329f;
      const float hrr = (compass.trueHeading - 135.0f - 90.0f) * 0.01745329f;
      int16_t hTipX = gx + (int16_t)lroundf(cosf(hr) * 18.0f);
      int16_t hTipY = gy + (int16_t)lroundf(sinf(hr) * 18.0f);
      int16_t p0x = gx + (int16_t)lroundf(cosf(hr) * 7.0f);
      int16_t p0y = gy + (int16_t)lroundf(sinf(hr) * 7.0f);
      int16_t p1x = gx + (int16_t)lroundf(cosf(hl) * 5.0f);
      int16_t p1y = gy + (int16_t)lroundf(sinf(hl) * 5.0f);
      int16_t p2x = gx + (int16_t)lroundf(cosf(hrr) * 5.0f);
      int16_t p2y = gy + (int16_t)lroundf(sinf(hrr) * 5.0f);
      _strip.drawLine(gx, gy, hTipX, hTipY, pal.text);
      _strip.fillTriangle(p0x, p0y, p1x, p1y, p2x, p2y, gps.valid ? pal.primary : pal.warn);
      _strip.drawTriangle(p0x, p0y, p1x, p1y, p2x, p2y, 0xFFFF);
    }

    // 10. North Arrow (top-left) + Compact Legend (top-right) — shift cleanly under Safety Banner if active
    const SafetyAlertRecord* topAlert = gSafetyGate.highestUnacked();
    const int16_t topWidgetY = (topAlert && topAlert->severity >= SG_WARNING) ? 69 : 53;
    if (oy < topWidgetY + 29 && oy + MATSYA_STRIP_H > topWidgetY) {
      _strip.fillRoundRect(4, topWidgetY - oy, 18, 22, 3, pal.surface);
      _strip.drawRoundRect(4, topWidgetY - oy, 18, 22, 3, pal.border);
      _strip.fillTriangle(13, topWidgetY + 3 - oy, 9, topWidgetY + 12 - oy, 17, topWidgetY + 12 - oy, pal.danger);
      _strip.setTextDatum(MC_DATUM);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString("N", 13, topWidgetY + 17 - oy, 1);

      _strip.fillRoundRect(rw - 68, topWidgetY - oy, 64, 24, 3, pal.surface);
      _strip.drawRoundRect(rw - 68, topWidgetY - oy, 64, 24, 3, pal.border);
      _strip.drawRect(rw - 64, topWidgetY + 4 - oy, 7, 7, pal.gridHigh);
      _strip.drawLine(rw - 64, topWidgetY + 10 - oy, rw - 58, topWidgetY + 4 - oy, pal.gridHigh);
      _strip.setTextDatum(ML_DATUM);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString("AI Hi", rw - 54, topWidgetY + 7 - oy, 1);
      _strip.fillCircle(rw - 61, topWidgetY + 17 - oy, 3, pal.pfzDot);
      _strip.drawString("PFZ", rw - 54, topWidgetY + 17 - oy, 1);
    }

    // 11. Floating Bottom-Left Mini-Compass & Steer Pill + Bottom-Right Scale Bar (y = 232..249)
    int16_t pillY = 232 - oy;
    if (pillY >= 0 && pillY + 17 <= MATSYA_STRIP_H) {
      const float targetBrg = NavMath::computeTrueBearingDeg(gps.latitude, gps.longitude, sel.lat, sel.lon);
      const float relDeg    = NavMath::computeRelativeSteeringDeg(targetBrg, compass.trueHeading);
      char hdgPill[18], cuePill[10];
      snprintf(hdgPill, sizeof(hdgPill), "HDG %03dT", (int)lroundf(compass.trueHeading));
      if (fabsf(relDeg) <= 5.0f) snprintf(cuePill, sizeof(cuePill), "ON");
      else if (relDeg > 0.0f)    snprintf(cuePill, sizeof(cuePill), "R%d", (int)lroundf(fabsf(relDeg)));
      else                       snprintf(cuePill, sizeof(cuePill), "L%d", (int)lroundf(fabsf(relDeg)));

      _strip.fillRoundRect(4, pillY, 88, 17, 3, pal.surface);
      _strip.drawRoundRect(4, pillY, 88, 17, 3, pal.border);
      _strip.setTextDatum(ML_DATUM);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString(hdgPill, 8, pillY + 8, 1);
      _strip.setTextDatum(MR_DATUM);
      _strip.setTextColor((fabsf(relDeg) <= 5.0f) ? pal.success : pal.primary, pal.surface);
      _strip.drawString(cuePill, 88, pillY + 8, 1);

      const float lonSpanKm = (b.maxLon - b.minLon) * 105.0f;
      const float barKm     = (st.chartZoomIdx == 0) ? 50.0f : ((st.chartZoomIdx == 1) ? 25.0f : 10.0f);
      int16_t barPx = (int16_t)lroundf((barKm / lonSpanKm) * (float)rw);
      if (barPx < 22) barPx = 22;
      if (barPx > 64) barPx = 64;
      char sbuf[12];
      if (st.unitsNm) snprintf(sbuf, sizeof(sbuf), "%.0fnm", barKm / 1.852f);
      else            snprintf(sbuf, sizeof(sbuf), "%.0fkm", barKm);
      const int16_t sbW = barPx + 36;
      const int16_t sbX = rw - sbW - 4;
      _strip.fillRoundRect(sbX, pillY + 1, sbW, 15, 3, pal.surface);
      _strip.drawRoundRect(sbX, pillY + 1, sbW, 15, 3, pal.border);
      _strip.drawFastHLine(sbX + 5, pillY + 11, barPx, pal.text);
      _strip.drawFastVLine(sbX + 5, pillY + 7, 5, pal.text);
      _strip.drawFastVLine(sbX + 5 + barPx, pillY + 7, 5, pal.text);
      _strip.setTextDatum(ML_DATUM);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString(sbuf, sbX + 8 + barPx, pillY + 8, 1);
    }
  }

  // Garmin Marine Pro Bottom Target & ETA Card (y = 252..296, h = 44) + SoftKeyBar (296..320)
  int16_t fy = 252 - oy;
  if (fy < MATSYA_STRIP_H && fy + 44 > 0) {
    const uint8_t cellCnt = gMarineStore.cellCount ? gMarineStore.cellCount : 1;
    const RuntimePhase4Cell& sel = gMarineStore.cells[st.selectedCellIdx % cellCnt];
    double dM = NavMath::haversineDistanceMeters(gps.latitude, gps.longitude, sel.lat, sel.lon);
    float brg = NavMath::computeTrueBearingDeg(gps.latitude, gps.longitude, sel.lat, sel.lon);
    char dbuf[14], rTop[18], l1[32], l2[46];
    formatDist(dM, st.unitsNm, dbuf, sizeof(dbuf));

    if (nav.valid && nav.etaMinutes >= 0.0f && gps.sogKnots >= 0.3f) {
      snprintf(rTop, sizeof(rTop), "ETA %.0fm", nav.etaMinutes);
    } else {
      snprintf(rTop, sizeof(rTop), "%s", dbuf);
    }

    _strip.fillRect(0, fy, MATSYA_TFT_W, 44, pal.surface);
    _strip.drawFastHLine(0, fy, MATSYA_TFT_W, pal.border);
    _strip.fillRect(0, fy + 1, 4, 43, st.targetLocked ? 0xFFE0 : pal.muted);

    snprintf(l1, sizeof(l1), "#%02d  %.1f%% %s",
             (int)(st.selectedCellIdx + 1),
             (float)sel.probTenths / 10.0f,
             (sel.tier == 3) ? "HIGH" : ((sel.tier == 2) ? "MOD" : "LOW"));
    snprintf(l2, sizeof(l2), "%s | %s | BRG %03dT | Hab %d%%",
             st.targetLocked ? "LOCKED" : "CURSOR",
             dbuf,
             (int)lroundf(brg),
             (int)sel.habPct);

    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(l1, 9, fy + 4, 2);
    _strip.setTextDatum(TR_DATUM);
    _strip.setTextColor(st.targetLocked ? 0xFFE0 : pal.primary, pal.surface);
    _strip.drawString(rTop, MATSYA_TFT_W - 6, fy + 4, 2);

    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(l2, 9, fy + 27, 1);
  }
  drawSoftKeyBar(oy, st, pal,
                 st.panMode ? "PAN N" : "< CELL",
                 st.panMode ? "PAN S" : "CELL >",
                 st.panMode ? "ZOOM"  : (st.targetLocked ? "UNLOCK" : "LOCK"),
                 "APPS");
}

void MatsyaChartplotterUI::drawHotspotsScreen(int16_t oy,
                                              const MatsyaUiState& st,
                                              const MatsyaPalette& pal,
                                              const GpsFix& gps) {
  drawTopbar(oy, st, pal, gps, "Fishing zones", MarineRuntimeStore::filterLabel(st.filterMode), pal.primary);

  // Fishing Decision Assistant Recommendation Card (y = 27..75)
  const FishingRecommendation rec = gMarineStore.recommendBestZone(gps.latitude, gps.longitude);
  int16_t ny = 27 - oy;
  if (ny < MATSYA_STRIP_H && ny + 48 > 0) {
    _strip.fillRect(6, ny, MATSYA_TFT_W - 12, 48, pal.primaryBg);
    _strip.drawRect(6, ny, MATSYA_TFT_W - 12, 48, pal.primary);
    char rline[42], dline[42], recDist[12];
    formatDist(rec.distKm * 1000.0, st.unitsNm, recDist, sizeof(recDist));
    if (rec.valid) {
      const RuntimePhase4Cell& rc = gMarineStore.cells[rec.cellIdx];
      snprintf(rline, sizeof(rline), "Rec:#%-2d Act%.1f%% Hab%d%% (%s)",
               (int)(rec.cellIdx + 1), (float)rc.probTenths / 10.0f, (int)rc.habPct, recDist);
      snprintf(dline, sizeof(dline), "Why: %s", rec.reason);
    } else {
      snprintf(rline, sizeof(rline), "Rec: Unavailable");
      snprintf(dline, sizeof(dline), "Why: No cells loaded");
    }
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.primary, pal.primaryBg);
    _strip.drawString(rline, 10, ny + 4, 1);
    _strip.setTextColor(pal.text, pal.primaryBg);
    _strip.drawString(dline, 10, ny + 18, 1);
    _strip.setTextColor(pal.muted, pal.primaryBg);
    _strip.drawString("Activity est - NOT guaranteed catch", 10, ny + 33, 1);
  }

  uint8_t idxBuf[MAX_RUNTIME_CELLS];
  const uint8_t cnt = gMarineStore.buildFilteredList(
      st.filterMode, gps.latitude, gps.longitude, idxBuf, MAX_RUNTIME_CELLS);

  if (cnt == 0) {
    drawCard(oy, 6, 86, MATSYA_TFT_W - 12, 54, pal, "Filter Result");
    int16_t ey = 112 - oy;
    if (ey >= 0 && ey + 16 <= MATSYA_STRIP_H) {
      _strip.setTextDatum(MC_DATUM);
      _strip.setTextColor(pal.warn, pal.surface);
      _strip.drawString("No zones in range (Hold NEXT: Filter)", MATSYA_TFT_W / 2, ey, 1);
    }
    drawSoftKeyBar(oy, st, pal, "UP", "FILTER", "STEER", "APPS");
    return;
  }

  const uint8_t cur = st.filteredCursor % cnt;
  size_t winStart = 0;
  if (cnt > 4 && cur >= 2) {
    winStart = cur - 2;
    if (winStart + 4 > cnt) winStart = cnt - 4;
  }

  char dbuf[14], consBuf[10], r1[38], r2[46];
  for (size_t row = 0; row < 4 && (winStart + row) < cnt; ++row) {
    uint8_t pos = static_cast<uint8_t>(winStart + row);
    uint8_t idx = idxBuf[pos];
    const RuntimePhase4Cell& c = gMarineStore.cells[idx];
    int16_t sy = 79 + (int16_t)row * 53 - oy;
    if (sy >= MATSYA_STRIP_H || sy + 50 <= 0) continue;

    bool active = (pos == cur);
    uint16_t bg = active ? pal.primary : pal.surface;
    uint16_t fg = active ? 0xFFFF : pal.text;

    _strip.fillRect(6, sy, MATSYA_TFT_W - 12, 49, bg);
    _strip.drawRect(6, sy, MATSYA_TFT_W - 12, 49, active ? pal.text : pal.border);

    double dM = NavMath::haversineDistanceMeters(gps.latitude, gps.longitude, c.lat, c.lon);
    formatDist(dM, st.unitsNm, dbuf, sizeof(dbuf));
    if (c.consistencyYears > 0) snprintf(consBuf, sizeof(consBuf), "%u/5y", (unsigned)c.consistencyYears);
    else                        snprintf(consBuf, sizeof(consBuf), "20-24");

    snprintf(r1, sizeof(r1), "#%-2d %.2fN,%.2fE [%s]",
             (int)(idx + 1), c.lat, c.lon, (c.tier == 3) ? "HIGH" : ((c.tier == 2) ? "MOD" : "LOW"));
    snprintf(r2, sizeof(r2), "A:%.1f%% H:%d%% %s C:%.0fkm %s",
             (float)c.probTenths / 10.0f, (int)c.habPct, dbuf, (float)c.distKmX10 / 10.0f, consBuf);

    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(fg, bg);
    _strip.drawString(r1, 11, sy + 5, 2);
    _strip.setTextColor(active ? 0xFFFF : pal.muted, bg);
    _strip.drawString(r2, 11, sy + 28, 1);
  }

  drawSoftKeyBar(oy, st, pal, "UP", "DOWN", "STEER", "APPS");
}

void MatsyaChartplotterUI::drawCompassNavScreen(int16_t oy,
                                                const MatsyaUiState& st,
                                                const MatsyaPalette& pal,
                                                const MarineBundle& bundle,
                                                const GpsFix& gps,
                                                const CompassState& compass) {
  const char* navBadge = compass.sensorReady ? (st.targetLocked ? "LOCKED" : "OPEN")
                       : ((gps.valid && gps.sogKnots >= 1.5f) ? "GPS COG" : "NO MAG");
  uint16_t navCol = compass.sensorReady ? pal.primary : pal.warn;
  drawTopbar(oy, st, pal, gps, "Navigation", navBadge, navCol);

  const uint8_t cellCnt = gMarineStore.cellCount ? gMarineStore.cellCount : 1;
  const RuntimePhase4Cell& sel = gMarineStore.cells[st.selectedCellIdx % cellCnt];
  const MobState& mob = gMarineFeatures.mob();
  const WaypointSlot* wpt = gMarineFeatures.activeWaypoint();
  double tgtLat = sel.lat;
  double tgtLon = sel.lon;
  char tgtTitle[24];
  if (mob.active) {
    tgtLat = mob.lat;
    tgtLon = mob.lon;
    snprintf(tgtTitle, sizeof(tgtTitle), "MOB RESCUE");
  } else if (wpt) {
    tgtLat = wpt->lat;
    tgtLon = wpt->lon;
    snprintf(tgtTitle, sizeof(tgtTitle), "WPT %.12s", wpt->name);
  } else {
    snprintf(tgtTitle, sizeof(tgtTitle), "Cell #%-2d (%.1f%%)", (int)(st.selectedCellIdx + 1), (float)sel.probTenths / 10.0f);
  }

  double dM = NavMath::haversineDistanceMeters(gps.latitude, gps.longitude, tgtLat, tgtLon);
  float brg = NavMath::computeTrueBearingDeg(gps.latitude, gps.longitude, tgtLat, tgtLon);
  float crab = 0.0f;
  float steer = brg;
  const bool hasCurrent = (bundle.conditions.current.speedKnots > 0.05f) && (bundle.conditions.hasLiveCurrent || bundle.loaded);
  if (hasCurrent) {
    steer = NavMath::computeDriftCompensatedHeading(
        brg, gps.sogKnots, bundle.conditions.current.speedKnots, bundle.conditions.current.dirDeg, crab);
  }
  float relSteer = NavMath::computeRelativeSteeringDeg(steer, compass.trueHeading);
  float eta = NavMath::computeEtaMinutes((float)dM, gps.sogKnots);

  // Top Heading + GPS Status Strip (y = 28..64)
  int16_t hy = 28 - oy;
  if (hy < MATSYA_STRIP_H && hy + 36 > 0) {
    _strip.fillRect(6, hy, 112, 34, pal.surface);
    _strip.drawRect(6, hy, 112, 34, pal.border);
    char hdgTxt[12], magTxt[18];
    snprintf(hdgTxt, sizeof(hdgTxt), "%03d T", (int)lroundf(compass.trueHeading));
    snprintf(magTxt, sizeof(magTxt), "MAG %03d %+.1f", (int)lroundf(compass.magneticHeading),
             NavMath::wrap180(compass.trueHeading - compass.magneticHeading));
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(hdgTxt, 12, hy + 4, 4);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(magTxt, 12, hy + 24, 1);

    _strip.fillRect(122, hy, 112, 34, pal.surface);
    _strip.drawRect(122, hy, 112, 34, pal.border);
    char g1[20], g2[20];
    snprintf(g1, sizeof(g1), "SAT:%u HDOP:%.1f", gps.satellites, gps.hdop);
    snprintf(g2, sizeof(g2), "%02u:%02u IST %02u:%02uZ", gps.hourIst, gps.minuteIst, gps.utcHour, gps.utcMinute);
    _strip.setTextColor(gps.hdopDegraded ? pal.warn : pal.primary, pal.surface);
    _strip.drawString(g1, 128, hy + 5, 1);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(g2, 128, hy + 19, 1);
  }

  // Rotating Compass Rose (y = 66..178)
  const int16_t cx = 120, cy = 122 - oy, r = 52;
  if (cy + r + 8 > 0 && cy - r - 8 < MATSYA_STRIP_H) {
    _strip.fillCircle(cx, cy, r, pal.surface);
    _strip.drawCircle(cx, cy, r, pal.border);
    _strip.drawCircle(cx, cy, r - 12, pal.border);

    const char* const card[4] = { "N", "E", "S", "W" };
    for (int d = 0; d < 360; d += 90) {
      float rr = ((float)d - compass.trueHeading - 90.0f) * 0.01745329f;
      _strip.setTextDatum(MC_DATUM);
      _strip.setTextColor((d == 0) ? pal.danger : pal.text, pal.surface);
      _strip.drawString(card[d / 90], cx + (int16_t)(cosf(rr) * (r - 14)), cy + (int16_t)(sinf(rr) * (r - 14)), 1);
    }

    // Target steer vector + green bug
    float sr = (relSteer - 90.0f) * 0.01745329f;
    int16_t dx = cx + (int16_t)(cosf(sr) * (r - 5));
    int16_t dy = cy + (int16_t)(sinf(sr) * (r - 5));
    _strip.drawLine(cx, cy, dx, dy, mob.active ? pal.danger : pal.primary);
    _strip.fillCircle(dx, dy, 4, mob.active ? pal.danger : pal.pfzDot);

    // Fixed boat bow chevron at center
    _strip.fillTriangle(cx, cy - 8, cx - 5, cy + 5, cx + 5, cy + 5, pal.text);
  }

  // Lower Telemetry Card (y = 180..292)
  int16_t ty = 180 - oy;
  if (ty < MATSYA_STRIP_H && ty + 112 > 0) {
    _strip.fillRect(6, ty, MATSYA_TFT_W - 12, 112, pal.surface);
    _strip.drawRect(6, ty, MATSYA_TFT_W - 12, 112, mob.active ? pal.danger : pal.border);

    char dbuf[14], ebuf[14], sbuf[14], l1[40], l2[40], l3[42], l4[42];
    formatDist(dM, st.unitsNm, dbuf, sizeof(dbuf));
    if (eta < 0.0f) snprintf(ebuf, sizeof(ebuf), "--");
    else            snprintf(ebuf, sizeof(ebuf), "%.0fm", eta);

    if (st.speedKmh) snprintf(sbuf, sizeof(sbuf), "%.1fkm/h", gps.sogKnots * KNOTS_TO_KMH);
    else             snprintf(sbuf, sizeof(sbuf), "%.1fkt", gps.sogKnots);

    const char* dirCue = (fabsf(relSteer) <= 5.0f) ? "ON CRS" : ((relSteer > 0.0f) ? "RIGHT" : "LEFT");
    snprintf(l1, sizeof(l1), "%s [%s]", tgtTitle, dirCue);
    snprintf(l2, sizeof(l2), "%s | SOG %s | ETA %s", dbuf, sbuf, ebuf);
    if (hasCurrent) {
      snprintf(l3, sizeof(l3), "BRG %03d | STR %03d | CRAB %+.0f (%s)",
               (int)lroundf(brg), (int)lroundf(steer), crab, bundle.conditions.current.cardinal);
    } else {
      snprintf(l3, sizeof(l3), "BRG %03d | STR %03d | CUR: N/A", (int)lroundf(brg), (int)lroundf(steer));
    }
    snprintf(l4, sizeof(l4), "AGE:%lus | ALT:%s | %s",
             (unsigned long)(gps.ageMs / 1000UL),
             gps.altitudeValid ? (snprintf(ebuf, sizeof(ebuf), "%.0fm", gps.altitudeM), ebuf) : "--",
             gps.positionJump ? "GPS JUMP!" : (gps.valid ? "FIX OK" : "SIM REF"));

    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.primary, pal.surface);
    _strip.drawString(l1, 12, ty + 7, 2);
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(l2, 12, ty + 31, 2);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(l3, 12, ty + 59, 1);
    _strip.setTextColor(gps.positionJump ? pal.danger : pal.muted, pal.surface);
    _strip.drawString(l4, 12, ty + 79, 1);
  }

  drawSoftKeyBar(oy, st, pal, "< CELL", "CELL >", st.targetLocked ? "UNLOCK" : "LOCK", "APPS");
}

void MatsyaChartplotterUI::drawConditionsScreen(int16_t oy,
                                                const MatsyaUiState& st,
                                                const MatsyaPalette& pal,
                                                const MarineBundle& bundle,
                                                const GpsFix& gps) {
  const SeaConditions& c = bundle.conditions;
  const bool anyLive = c.hasLiveWave || c.hasLiveWind || c.hasLiveSst || c.hasLiveCurrent;
  const bool hasWx   = anyLive || c.hasCachedSnapshot || bundle.fromNvs || bundle.fromSd;
  const char* condBadge = (!c.isStale && anyLive) ? "LIVE"
                        : (bundle.fromNvs ? "NVS" : (bundle.fromSd ? "SD" : (hasWx ? "CACHED" : "NONE")));
  uint16_t condCol      = (!c.isStale && anyLive) ? pal.success : (hasWx ? pal.primary : pal.muted);
  drawTopbar(oy, st, pal, gps, "Weather", condBadge, condCol);

  // Summary Banner + Forecast Provenance (y = 26..54)
  int16_t smY = 26 - oy;
  if (smY < MATSYA_STRIP_H && smY + 28 > 0) {
    const bool overWave = hasWx && (c.waveHeightM >= st.cfgMaxWaveM);
    const bool overWind = hasWx && (c.windSpeedKnots >= st.cfgMaxWindKnots);
    const bool modCond  = hasWx && ((c.waveHeightM >= st.cfgMaxWaveM * 0.65f) ||
                                    (c.windSpeedKnots >= st.cfgMaxWindKnots * 0.65f));
    const char* level   = !hasWx ? "NO DATA"
                        : ((overWave || overWind) ? "ROUGH SEA" : (modCond ? "MODERATE" : "FAVOURABLE"));
    uint16_t sCol       = !hasWx ? pal.muted
                        : ((overWave || overWind) ? pal.danger : (modCond ? pal.warn : pal.success));
    char l1[36], l2[42];
    snprintf(l1, sizeof(l1), "%s%s", level, c.isStale ? " [CACHED]" : " [LIVE]");
    snprintf(l2, sizeof(l2), "%s | %s", c.forecastTime, c.advisorySource);
    _strip.fillRoundRect(6, smY, MATSYA_TFT_W - 12, 28, 4, pal.surfaceMuted);
    _strip.drawRoundRect(6, smY, MATSYA_TFT_W - 12, 28, 4, sCol);
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(sCol, pal.surfaceMuted);
    _strip.drawString(l1, 10, smY + 3, 1);
    _strip.setTextColor(pal.muted, pal.surfaceMuted);
    _strip.drawString(l2, 10, smY + 15, 1);
  }

  // 2x3 Garmin Marine Instrument Gauge Grid (Font 4 26px bold digits + Font 2 units)
  struct GaugeCard {
    const char* label;
    char        bigVal[14];
    char        unit[10];
    char        sub[22];
    uint16_t    col;
    uint8_t     fontId;
  };
  GaugeCard cards[6];

  // 0: WIND
  cards[0].label  = "WIND";
  cards[0].fontId = 4;
  if (hasWx) {
    if (st.speedKmh) {
      snprintf(cards[0].bigVal, 14, "%.0f", c.windSpeedKnots * KNOTS_TO_KMH);
      snprintf(cards[0].unit, 10, "km");
    } else {
      snprintf(cards[0].bigVal, 14, "%.1f", c.windSpeedKnots);
      snprintf(cards[0].unit, 10, "kt");
    }
    snprintf(cards[0].sub, 22, "Dir %s (Lim %.0f)", c.windDir, st.speedKmh ? st.cfgMaxWindKnots * KNOTS_TO_KMH : st.cfgMaxWindKnots);
    cards[0].col = (c.windSpeedKnots >= st.cfgMaxWindKnots) ? pal.danger : pal.text;
  } else {
    snprintf(cards[0].bigVal, 14, "--");
    cards[0].unit[0] = '\0';
    snprintf(cards[0].sub, 22, "Sync required");
    cards[0].col = pal.muted;
  }

  // 1: WAVES
  cards[1].label  = "WAVES";
  cards[1].fontId = 4;
  if (hasWx) {
    snprintf(cards[1].bigVal, 14, "%.2f", c.waveHeightM);
    snprintf(cards[1].unit, 10, "m");
    snprintf(cards[1].sub, 22, "Per %.1fs (Lim %.1fm)", c.wavePeriodS, st.cfgMaxWaveM);
    cards[1].col = (c.waveHeightM >= st.cfgMaxWaveM) ? pal.danger : pal.text;
  } else {
    snprintf(cards[1].bigVal, 14, "--");
    cards[1].unit[0] = '\0';
    snprintf(cards[1].sub, 22, "Sync required");
    cards[1].col = pal.muted;
  }

  // 2: SEA TEMP
  cards[2].label  = "SEA TEMP";
  cards[2].fontId = 4;
  if (hasWx && c.sstC > 1.0f) {
    snprintf(cards[2].bigVal, 14, "%.1f", c.sstC);
    snprintf(cards[2].unit, 10, "C");
    snprintf(cards[2].sub, 22, c.thermalFront ? "+Thermal Front!" : "Normal gradient");
    cards[2].col = c.thermalFront ? pal.primary : pal.text;
  } else {
    snprintf(cards[2].bigVal, 14, "--");
    cards[2].unit[0] = '\0';
    snprintf(cards[2].sub, 22, "No SST feed");
    cards[2].col = pal.muted;
  }

  // 3: CURRENT
  cards[3].label  = "CURRENT";
  cards[3].fontId = 4;
  if (hasWx) {
    snprintf(cards[3].bigVal, 14, "%.2f", c.current.speedKnots);
    snprintf(cards[3].unit, 10, "kt");
    snprintf(cards[3].sub, 22, "Set %s (%d deg)", c.current.cardinal, (int)c.current.dirDeg);
    cards[3].col = pal.text;
  } else {
    snprintf(cards[3].bigVal, 14, "--");
    cards[3].unit[0] = '\0';
    snprintf(cards[3].sub, 22, "No CMEMS feed");
    cards[3].col = pal.muted;
  }

  // 4: TIDE & SUN
  cards[4].label   = "TIDE & SUN";
  cards[4].fontId  = 2;
  snprintf(cards[4].bigVal, 14, "%.12s", c.tideState);
  cards[4].unit[0] = '\0';
  snprintf(cards[4].sub, 22, "%s - %s IST", c.sunriseIst, c.sunsetIst);
  cards[4].col = (strcmp(c.tideState, "UNAVAILABLE") == 0) ? pal.muted : pal.text;

  // 5: FISHING WINDOW
  cards[5].label   = "WINDOW";
  cards[5].fontId  = 2;
  snprintf(cards[5].bigVal, 14, "%.13s", c.optimalWindow);
  cards[5].unit[0] = '\0';
  snprintf(cards[5].sub, 22, "%.19s", c.safetyStatus);
  cards[5].col = (strcmp(c.safetyStatus, "SAFE_CONFIRMED") == 0) ? pal.success : pal.primary;

  for (int i = 0; i < 6; ++i) {
    const int16_t gx = (i % 2 == 0) ? 6 : 122;
    const int16_t gy = 58 + (i / 2) * 79 - oy;
    if (gy >= MATSYA_STRIP_H || gy + 75 <= 0) continue;

    _strip.fillRoundRect(gx, gy, 112, 75, 5, pal.surface);
    _strip.drawRoundRect(gx, gy, 112, 75, 5, pal.border);

    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(cards[i].label, gx + 8, gy + 5, 1);

    _strip.setTextColor(cards[i].col, pal.surface);
    if (cards[i].fontId == 4) {
      _strip.drawString(cards[i].bigVal, gx + 8, gy + 20, 4);
      if (cards[i].unit[0] != '\0') {
        const int16_t numW = _strip.textWidth(cards[i].bigVal, 4);
        _strip.setTextColor(pal.muted, pal.surface);
        _strip.drawString(cards[i].unit, gx + 11 + numW, gy + 27, 2);
      }
    } else {
      _strip.drawString(cards[i].bigVal, gx + 8, gy + 26, 2);
    }

    _strip.setTextColor((i == 2 && c.thermalFront) ? pal.primary : pal.muted, pal.surface);
    _strip.drawString(cards[i].sub, gx + 8, gy + 57, 1);
  }

  drawSoftKeyBar(oy, st, pal, "< OVW", "SYNC >", "SYNC WX", "APPS");
}

void MatsyaChartplotterUI::drawHarbourSyncScreen(int16_t oy,
                                                 const MatsyaUiState& st,
                                                 const MatsyaPalette& pal,
                                                 const MarineBundle& bundle,
                                                 const GpsFix& gps,
                                                 const SyncProgress& sync) {
  drawTopbar(oy, st, pal, gps, "Data sync", sync.active ? "SYNCING" : "WIFI OFF", sync.active ? pal.warn : pal.primary);

  int16_t by = 28 - oy;
  if (by < MATSYA_STRIP_H && by + 258 > 0) {
    _strip.fillRect(8, by, MATSYA_TFT_W - 16, 256, pal.surface);
    _strip.drawRect(8, by, MATSYA_TFT_W - 16, 256, pal.border);
    _strip.fillRect(8, by, MATSYA_TFT_W - 16, 22, pal.surfaceMuted);
    _strip.setTextDatum(ML_DATUM);
    _strip.setTextColor(pal.text, pal.surfaceMuted);
    _strip.drawString("Backend /api/v1/marine_bundle Sync", 14, by + 11, 1);

    char b1[38], b2[38], b3[42], b4[42];
    snprintf(b1, sizeof(b1), "%s (%d%%)", sync.stage, (int)sync.pct);
    snprintf(b2, sizeof(b2), "Cells:%u  PFZ:%u  %lu B",
             (unsigned)gMarineStore.cellCount,
             (unsigned)gMarineStore.pfzCount,
             (unsigned long)bundle.bundleBytes);
    snprintf(b3, sizeof(b3), "Gen:%s", bundle.generatedAt);
    snprintf(b4, sizeof(b4), "Src:%.28s (v%s)", bundle.source, bundle.schemaVersion);

    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(b1, 14, by + 32, 2);

    drawLoadingBar(oy, 14, 28 + 58, MATSYA_TFT_W - 28, 16, sync.pct, pal.primary, pal);

    _strip.setTextColor(sync.active ? pal.primary : (sync.success ? pal.success : pal.muted), pal.surface);
    _strip.drawString(sync.detail[0] ? sync.detail : (bundle.fromNvs ? "NVS Flash Weather+Grid cache active" : (st.sdPresent ? "SD /marine_data.json ready" : "Verified baseline snapshot active")), 14, by + 84, 1);
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(b2, 14, by + 106, 1);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString(b3, 14, by + 126, 1);
    _strip.drawString(b4, 14, by + 146, 1);
    _strip.drawString("NVS Flash: CRC32 weather cache (No SD req)", 14, by + 170, 1);
    _strip.drawString("SD Card  : Atomic tmp -> verify -> rename", 14, by + 190, 1);
    _strip.drawString("Battery  : WiFi.mode(WIFI_OFF) after sync", 14, by + 210, 1);
    _strip.setTextColor(pal.primary, pal.surface);
    _strip.drawString("Press LOCK or Hold PAGE 3s to sync now", 14, by + 234, 1);
  }

  drawSoftKeyBar(oy, st, pal, "< WX", "CAL >", sync.active ? "BUSY" : "SYNC", "APPS");
}

void MatsyaChartplotterUI::drawCompassCalScreen(int16_t oy,
                                                const MatsyaUiState& st,
                                                const MatsyaPalette& pal,
                                                const GpsFix& gps,
                                                const CompassState& compass) {
  drawTopbar(oy, st, pal, gps, "Calibration", compass.calibrating ? "ACTIVE" : "NVS OK", pal.primary);

  int16_t by = 32 - oy;
  if (by < MATSYA_STRIP_H && by + 198 > 0) {
    _strip.fillRect(8, by, MATSYA_TFT_W - 16, 196, pal.surface);
    _strip.drawRect(8, by, MATSYA_TFT_W - 16, 196, pal.border);
    _strip.fillRect(8, by, MATSYA_TFT_W - 16, 22, pal.surfaceMuted);
    _strip.setTextDatum(ML_DATUM);
    _strip.setTextColor(pal.text, pal.surfaceMuted);
    _strip.drawString("MLX90393 Figure-8 Calibration", 14, by + 11, 1);

    char cbuf[36];
    snprintf(cbuf, sizeof(cbuf), "Progress: %d%%", (int)compass.calProgressPct);
    _strip.setTextDatum(TL_DATUM);
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(cbuf, 14, by + 34, 2);

    _strip.drawRect(14, by + 62, MATSYA_TFT_W - 28, 16, pal.border);
    int16_t fw = ((MATSYA_TFT_W - 32) * (int16_t)compass.calProgressPct) / 100;
    if (fw > 0) _strip.fillRect(16, by + 64, fw, 12, pal.success);

    snprintf(cbuf, sizeof(cbuf), "RAW X:%d Y:%d Z:%d", (int)compass.rawX, (int)compass.rawY, (int)compass.rawZ);
    _strip.setTextColor(pal.primary, pal.surface);
    _strip.drawString(cbuf, 14, by + 94, 1);
    snprintf(cbuf, sizeof(cbuf), "Mag %03d | True %03d (-0.5W)", (int)lroundf(compass.magneticHeading), (int)lroundf(compass.trueHeading));
    _strip.setTextColor(pal.text, pal.surface);
    _strip.drawString(cbuf, 14, by + 116, 1);
    _strip.setTextColor(pal.muted, pal.surface);
    _strip.drawString("Rotate unit slowly in figure-8 (10s)", 14, by + 144, 1);
    _strip.drawString("Press LOCK to start 10s calibration", 14, by + 164, 1);
  }

  drawSoftKeyBar(oy, st, pal, "---", "---", compass.calibrating ? "CANCEL" : "START", "APPS");
}

void MatsyaChartplotterUI::drawDisplaySysScreen(int16_t oy,
                                                const MatsyaUiState& st,
                                                const MatsyaPalette& pal,
                                                const MarineBundle& /*bundle*/,
                                                const GpsFix& gps,
                                                const CompassState& compass) {
  (void)compass;
  static constexpr uint8_t MENU_COUNT = 20;
  char topBadge[10];
  snprintf(topBadge, sizeof(topBadge), "%u/%u", (unsigned)(st.sysCursor + 1), (unsigned)MENU_COUNT);
  drawTopbar(oy, st, pal, gps, "Layers & Sys", topBadge, pal.primary);

  const char* const labels[MENU_COUNT] = {
    "Layer: Phase4 grid (97)",
    "Layer: INCOIS PFZ",
    "Layer: Landing centres",
    "Layer: Bathymetry",
    "Layer: Malvan MPA",
    "Layer: Breadcrumb track",
    "Layer: Waypoints (16)",
    "Layer: Boat vector",
    "Display Theme",
    "Distance Units",
    "Speed Units",
    "Mag Declination",
    "Auto Harbour Sync",
    "Wave Alert Limit",
    "Tool: Safety Alerts",
    "Tool: Wpts / Trip / Hbr",
    "Tool: Anchor Watch",
    "Tool: System Diags",
    "QA: Fault Preview",
    "EMRG: Trigger MOB"
  };

  const uint8_t cur = st.sysCursor % MENU_COUNT;
  const uint8_t startIdx = (cur >= 7) ? (cur - 7) : 0;

  char val[18];
  for (uint8_t row = 0; row < 8; ++row) {
    const uint8_t i = startIdx + row;
    if (i >= MENU_COUNT) break;
    int16_t sy = 26 + row * 32 - oy;
    if (sy >= MATSYA_STRIP_H || sy + 32 <= 0) continue;

    bool active = (cur == i);
    uint16_t bg = (i == 19) ? (active ? pal.danger : pal.surfaceMuted)
                : (active ? pal.primary : pal.surface);
    uint16_t fg = (i == 19) ? (active ? 0xFFFF : pal.danger)
                : (active ? 0xFFFF : pal.text);

    _strip.fillRect(6, sy, MATSYA_TFT_W - 12, 29, bg);
    _strip.drawRect(6, sy, MATSYA_TFT_W - 12, 29, active ? pal.text : pal.border);

    switch (i) {
      case 0:  snprintf(val, sizeof(val), "%s", st.showGrid ? "ON" : "OFF"); break;
      case 1:  snprintf(val, sizeof(val), "%s", st.showPfz ? "ON" : "OFF"); break;
      case 2:  snprintf(val, sizeof(val), "%s", st.showLanding ? "ON" : "OFF"); break;
      case 3:  snprintf(val, sizeof(val), "%s", st.showBathy ? "ON" : "OFF"); break;
      case 4:  snprintf(val, sizeof(val), "%s", st.showMpa ? "ON" : "OFF"); break;
      case 5:  snprintf(val, sizeof(val), "%s", st.showTrack ? "ON" : "OFF"); break;
      case 6:  snprintf(val, sizeof(val), "%s", st.showWaypoints ? "ON" : "OFF"); break;
      case 7:  snprintf(val, sizeof(val), "%s", st.showBoat ? "ON" : "OFF"); break;
      case 8:  snprintf(val, sizeof(val), "%s", (st.theme == MATSYA_THEME_LIGHT) ? "DAY" : ((st.theme == MATSYA_THEME_DARK) ? "NIGHT" : "RED")); break;
      case 9:  snprintf(val, sizeof(val), "%s", st.unitsNm ? "NM" : "KM"); break;
      case 10: snprintf(val, sizeof(val), "%s", st.speedKmh ? "KM/H" : "KTS"); break;
      case 11: snprintf(val, sizeof(val), "%+.1f deg", st.cfgMagDeclDeg); break;
      case 12: snprintf(val, sizeof(val), "%s", st.cfgAutoSync ? "ON" : "OFF"); break;
      case 13: snprintf(val, sizeof(val), "%.1f m", st.cfgMaxWaveM); break;
      case 14: snprintf(val, sizeof(val), "OPEN (%u)", gSafetyGate.activeCount()); break;
      case 15: snprintf(val, sizeof(val), "OPEN (%u)", gMarineFeatures.usedWaypointCount()); break;
      case 16: snprintf(val, sizeof(val), "%s", gMarineFeatures.anchor().active ? "ACTIVE" : "OPEN"); break;
      case 17: snprintf(val, sizeof(val), "OPEN"); break;
      case 18: snprintf(val, sizeof(val), "%s",
                        (st.faultPreviewMask & MALERT_NO_GPS) ? "NO GPS"
                        : ((st.faultPreviewMask & MALERT_NO_SD) ? "NO SD"
                        : ((st.faultPreviewMask & MALERT_NO_COMPASS) ? "NO MAG"
                        : ((st.faultPreviewMask & MALERT_NO_WIFI) ? "NO WIFI"
                        : ((st.faultPreviewMask & MALERT_BAD_BUNDLE) ? "BAD BDL" : "NONE")))));
               break;
      case 19:
      default: snprintf(val, sizeof(val), "MARK"); break;
    }

    _strip.setTextDatum(ML_DATUM);
    _strip.setTextColor(fg, bg);
    _strip.drawString(labels[i], 12, sy + 14, 1);
    _strip.setTextDatum(MR_DATUM);
    _strip.drawString(val, MATSYA_TFT_W - 12, sy + 14, 1);
  }

  drawSoftKeyBar(oy, st, pal, "UP", "DOWN", "TOGGLE", "APPS");
}

void MatsyaChartplotterUI::drawDiagnosticsOverlay(int16_t oy,
                                                  const MatsyaUiState& st,
                                                  const MatsyaPalette& pal,
                                                  const MarineBundle& bundle,
                                                  const GpsFix& gps,
                                                  const CompassState& compass) {
  const uint8_t page = st.overlayCursor % 2;
  drawTopbar(oy, st, pal, gps, "System Diags", (page == 0) ? "1/2 SYS" : "2/2 EXT", pal.primary);

  if (page == 0) {
    // Page 0: Live Sensors, Memory, Sync & Radio Diagnostics
    drawCard(oy, 6, 28, MATSYA_TFT_W - 12, 134, pal, "SENSORS & HARDWARE STATUS");
    int16_t y0 = 50 - oy;
    if (y0 < MATSYA_STRIP_H && y0 + 112 > 0) {
      char s1[40], s2[40], s3[40], s4[40], s5[40];
      snprintf(s1, sizeof(s1), "FW v%s (Schema v%s)", FIRMWARE_VERSION, bundle.schemaVersion);
      snprintf(s2, sizeof(s2), "GPS:%s Sats:%u HDOP:%.1f Ch:%lu",
               gps.valid ? "FIX" : "WAIT", gps.satellites, gps.hdop,
               static_cast<unsigned long>(st.diagGpsChars));
      snprintf(s3, sizeof(s3), "MLX90393:0x%02X Cal:%s Hdg:%03dT",
               compass.i2cAddr, compass.calibrated ? "Y" : "N", (int)lroundf(compass.trueHeading));
      snprintf(s4, sizeof(s4), "RAW X:%d Y:%d Z:%d", compass.rawX, compass.rawY, compass.rawZ);
      snprintf(s5, sizeof(s5), "SD:%s | WiFi:%s | Ok:%u Fail:%u",
               st.sdPresent ? "MOUNTED" : "ABSENT",
               st.diagWifiActive ? "ON" : "OFF",
               (unsigned)st.diagSyncOkCount,
               (unsigned)st.diagSyncFailCount);

      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(pal.primary, pal.surface);
      _strip.drawString(s1, 12, y0 + 2, 1);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString(s2, 12, y0 + 22, 1);
      _strip.drawString(s3, 12, y0 + 42, 1);
      _strip.setTextColor(pal.muted, pal.surface);
      _strip.drawString(s4, 12, y0 + 62, 1);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString(s5, 12, y0 + 82, 1);
    }

    drawCard(oy, 6, 168, MATSYA_TFT_W - 12, 120, pal, "HEAP, FLASH & UPTIME");
    int16_t y1 = 190 - oy;
    if (y1 < MATSYA_STRIP_H && y1 + 96 > 0) {
      const uint32_t upSec = millis() / 1000UL;
      char m1[40], m2[40], m3[40], m4[40];
      snprintf(m1, sizeof(m1), "FreeHeap:%luB  Min:%luB",
               static_cast<unsigned long>(ESP.getFreeHeap()),
               static_cast<unsigned long>(ESP.getMinFreeHeap()));
      snprintf(m2, sizeof(m2), "Sketch:%luKB  Free:%luKB",
               static_cast<unsigned long>(ESP.getSketchSize() / 1024UL),
               static_cast<unsigned long>(ESP.getFreeSketchSpace() / 1024UL));
      snprintf(m3, sizeof(m3), "Uptime: %02lu:%02lu:%02lu | Track:%u",
               upSec / 3600UL, (upSec % 3600UL) / 60UL, upSec % 60UL,
               (unsigned)gMarineFeatures.trackCount());
      snprintf(m4, sizeof(m4), "LastSyncErr: %.24s", st.diagLastSyncErr[0] ? st.diagLastSyncErr : "None");

      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString(m1, 12, y1 + 4, 1);
      _strip.drawString(m2, 12, y1 + 24, 1);
      _strip.drawString(m3, 12, y1 + 44, 1);
      _strip.setTextColor((st.diagSyncFailCount > 0) ? pal.warn : pal.muted, pal.surface);
      _strip.drawString(m4, 12, y1 + 66, 1);
    }
  } else {
    // Page 1: External Expansion Buses (Honest NOT CONNECTED) + Verified Pin Map
    size_t extCnt = 0;
    const ExtHardwareDescriptor* ext = getExtHardwareDescriptors(extCnt);
    drawCard(oy, 6, 28, MATSYA_TFT_W - 12, 142, pal, "EXTERNAL EXPANSION BUS");
    for (size_t i = 0; i < extCnt && i < 4; ++i) {
      const int16_t ey = 52 + (int16_t)i * 28 - oy;
      if (ey >= MATSYA_STRIP_H || ey + 24 <= 0) continue;
      char e1[34], e2[34];
      snprintf(e1, sizeof(e1), "%s", ext[i].name);
      snprintf(e2, sizeof(e2), "%s | %s", ext[i].protocol, ext[i].pinHint);
      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString(e1, 12, ey, 1);
      _strip.setTextDatum(TR_DATUM);
      _strip.setTextColor(ext[i].connected ? pal.success : pal.muted, pal.surface);
      _strip.drawString(ext[i].statusText, MATSYA_TFT_W - 12, ey, 1);
      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(pal.muted, pal.surface);
      _strip.drawString(e2, 12, ey + 11, 1);
    }

    drawCard(oy, 6, 176, MATSYA_TFT_W - 12, 112, pal, "VERIFIED ESP32 PIN MAP");
    int16_t py = 200 - oy;
    if (py < MATSYA_STRIP_H && py + 84 > 0) {
      _strip.setTextDatum(TL_DATUM);
      _strip.setTextColor(pal.text, pal.surface);
      _strip.drawString("VSPI: SCK18 MISO19 MOSI23 TFT15 SD5", 12, py + 2, 1);
      _strip.drawString("TFT Ctrl: DC=2  RST=4 (ST7789 240x320)", 12, py + 20, 1);
      _strip.drawString("UART2 GPS: RX=16 TX=17 | I2C: 21/22", 12, py + 38, 1);
      _strip.drawString("Btns: PRV32 NXT33 LCK25 PGE26", 12, py + 56, 1);
    }
  }

  drawSoftKeyBar(oy, st, pal, "PRV:PG1", "NXT:PG2", "LCK:PG", "PGE:CLS");
}
#endif
