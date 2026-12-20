/**
 * MatsyaAI Offline Marine Chartplotter & Fishing Hotspot Navigator
 * Target: DOIT ESP32 DEVKIT V1 (30-pin ESP32-WROOM-32)
 *
 * Pin summary (3.3V logic):
 * - VSPI Shared: MOSI=23, MISO=19, SCK=18 | ST7789 TFT CS=15, DC=2, RST=4 | SD CS=5
 * - UART2 GNSS:  RX2=16, TX2=17 (9600 bps, u-blox NEO-6M GY-GPS6MV2)
 * - I2C Compass: SDA=21, SCL=22 (SmartElex MLX90393)
 * - Buttons: PREV=32, NEXT=33, LOCK=25, PAGE_SYNC=26 (INPUT_PULLUP, Active LOW)
 */

#include <Arduino.h>
#include <WiFi.h>

#include "config.h"
#include "data_sync.h"
#include "marine_store.h"
#include "marine_features.h"
#include "nav_engine.h"
#include "phase4_grid_data.h"
#include "safety_gate.h"
#include "settings_store.h"
#include "ui_chartplotter_v2.h"
#include "ui_garmin.h"

namespace {

struct DebouncedButton {
  uint8_t  pin;
  bool     stablePressed    = false;
  bool     lastRawPressed   = false;
  uint32_t lastDebounceMs   = 0;
  uint32_t pressStartMs     = 0;
  bool     longEventFired   = false;
  uint32_t lastShortUpMs    = 0;
  bool     pendingSingleTap = false;

  explicit DebouncedButton(uint8_t p) : pin(p) {}

  void begin() {
    pinMode(pin, INPUT_PULLUP);
    const bool pressed = (digitalRead(pin) == LOW);
    stablePressed      = pressed;
    lastRawPressed     = pressed;
    lastDebounceMs     = millis();
  }
};

struct ButtonEvent {
  bool shortPress   = false;
  bool doublePress  = false;
  bool longHoldCtx  = false;
  bool longHoldCal  = false;
  bool longHoldSync = false;
};

ButtonEvent pollButton(DebouncedButton& btn, bool enableDoubleTap, uint32_t longThresholdMs) {
  ButtonEvent ev;
  const uint32_t now = millis();
  const bool rawPressed = (digitalRead(btn.pin) == LOW);

  if (rawPressed != btn.lastRawPressed) {
    btn.lastRawPressed = rawPressed;
    btn.lastDebounceMs = now;
  }

  if ((now - btn.lastDebounceMs) >= BTN_DEBOUNCE_MS) {
    if (rawPressed != btn.stablePressed) {
      btn.stablePressed = rawPressed;
      if (btn.stablePressed) {
        btn.pressStartMs   = now;
        btn.longEventFired = false;
      } else {
        const uint32_t heldMs = now - btn.pressStartMs;
        if (!btn.longEventFired && heldMs < BTN_SHORT_MAX_MS) {
          if (enableDoubleTap) {
            if (btn.pendingSingleTap && (now - btn.lastShortUpMs) <= BTN_DOUBLE_CLICK_MS) {
              btn.pendingSingleTap = false;
              ev.doublePress       = true;
            } else {
              btn.pendingSingleTap = true;
              btn.lastShortUpMs    = now;
            }
          } else {
            ev.shortPress = true;
          }
        }
      }
    } else if (btn.stablePressed && !btn.longEventFired) {
      if ((now - btn.pressStartMs) >= longThresholdMs) {
        btn.longEventFired   = true;
        btn.pendingSingleTap = false;
        if (longThresholdMs >= BTN_LONG_SYNC_MS) {
          ev.longHoldSync = true;
        } else if (longThresholdMs >= BTN_LONG_CAL_MS) {
          ev.longHoldCal = true;
        } else {
          ev.longHoldCtx = true;
        }
      }
    }
  }

  if (enableDoubleTap && btn.pendingSingleTap && !btn.stablePressed) {
    if ((now - btn.lastShortUpMs) > BTN_DOUBLE_CLICK_MS) {
      btn.pendingSingleTap = false;
      ev.shortPress        = true;
    }
  }
  return ev;
}

NavEngine       gNav;
DataSyncManager gSync;
MarineBundle    gBundle;
MarineSettings  gSettings;
uint32_t        gLastRenderMs = 0;

DebouncedButton gBtnPrev(PIN_BTN_PREV);
DebouncedButton gBtnNext(PIN_BTN_NEXT);
DebouncedButton gBtnLock(PIN_BTN_LOCK);
DebouncedButton gBtnPage(PIN_BTN_PAGE_SYNC);

#if MATSYA_USE_CHARTPLOTTER_V2
TFT_eSPI             gTft;
MatsyaChartplotterUI gChartUi(gTft);
MatsyaUiState        gUiState      = MatsyaChartplotterUI::makeDefaultState();
SyncProgress         gSyncProgress{};
bool                 gWasCalibrating  = false;
bool                 gArrivedToastSent = false;
uint8_t              gLastArrivalCell  = 255;

void applyLoadedSettings() {
  gUiState.theme           = static_cast<MatsyaTheme>(gSettings.theme % 3);
  gUiState.unitsNm         = gSettings.unitsNm;
  gUiState.speedKmh        = gSettings.speedKmh;
  gUiState.cfgMaxWaveM     = gSettings.maxWaveM;
  gUiState.cfgMaxWindKnots = gSettings.maxWindKnots;
  gUiState.showGrid        = gSettings.showGrid;
  gUiState.showPfz         = gSettings.showPfz;
  gUiState.showLanding     = gSettings.showLanding;
  gUiState.showBathy       = gSettings.showBathy;
  gUiState.showMpa         = gSettings.showMpa;
  gUiState.showTrack       = gSettings.showTrack;
  gUiState.showWaypoints   = gSettings.showWaypoints;
  gUiState.showBoat        = gSettings.showBoat;
  gUiState.cfgMagDeclDeg   = gSettings.magDeclinationDeg;
  gUiState.cfgAutoSync     = gSettings.autoSyncEnabled;
}

void persistDirtySettings() {
  if (!gUiState.settingsDirty) return;
  gSettings.theme             = static_cast<uint8_t>(gUiState.theme);
  gSettings.unitsNm           = gUiState.unitsNm;
  gSettings.speedKmh          = gUiState.speedKmh;
  gSettings.magDeclinationDeg = gUiState.cfgMagDeclDeg;
  gSettings.autoSyncEnabled   = gUiState.cfgAutoSync;
  gSettings.maxWaveM          = gUiState.cfgMaxWaveM;
  gSettings.maxWindKnots      = gUiState.cfgMaxWindKnots;
  gSettings.showGrid          = gUiState.showGrid;
  gSettings.showPfz           = gUiState.showPfz;
  gSettings.showLanding       = gUiState.showLanding;
  gSettings.showBathy         = gUiState.showBathy;
  gSettings.showMpa           = gUiState.showMpa;
  gSettings.showTrack         = gUiState.showTrack;
  gSettings.showWaypoints     = gUiState.showWaypoints;
  gSettings.showBoat          = gUiState.showBoat;
  gNav.setMagneticDeclination(gSettings.magDeclinationDeg);
  SettingsStore::save(gSettings);
  gUiState.settingsDirty = false;
}

void getActiveTargetCoords(double& outLat, double& outLon, bool& outLockedOrEmergency) {
  if (gMarineFeatures.mob().active) {
    outLat = gMarineFeatures.mob().lat;
    outLon = gMarineFeatures.mob().lon;
    outLockedOrEmergency = true;
    return;
  }
  const WaypointSlot* wp = gMarineFeatures.activeWaypoint();
  if (wp) {
    outLat = wp->lat;
    outLon = wp->lon;
    outLockedOrEmergency = true;
    return;
  }
  const uint8_t cnt = gMarineStore.cellCount ? gMarineStore.cellCount : 1;
  const RuntimePhase4Cell& cell = gMarineStore.cells[gUiState.selectedCellIdx % cnt];
  outLat = cell.lat;
  outLon = cell.lon;
  outLockedOrEmergency = gUiState.targetLocked;
}

void evaluateSafetyGateNow() {
  double tgtLat = 0.0, tgtLon = 0.0;
  bool tgtValid = false;
  getActiveTargetCoords(tgtLat, tgtLon, tgtValid);
  gSafetyGate.evaluate(
      gNav.gps(),
      gNav.compass(),
      gBundle,
      gSync.isSdReady(),
      gSync.consecutiveFailures(),
      gSync.lastError(),
      gSettings.maxWaveM,
      gSettings.maxWindKnots,
      gMarineFeatures.mob().active,
      gMarineFeatures.anchor().dragging,
      gMarineFeatures.anchor().currentDistM,
      tgtLat,
      tgtLon,
      tgtValid,
      millis());
}

void refreshUiAlertFlags() {
  evaluateSafetyGateNow();
  uint8_t alerts = MALERT_NONE;
  if (!gNav.gps().valid) {
    alerts |= MALERT_NO_GPS;
  }
  if (!gSync.isSdReady()) {
    alerts |= MALERT_NO_SD;
  }
  if (!gNav.compass().sensorReady) {
    alerts |= MALERT_NO_COMPASS;
  }
  gUiState.sdPresent         = gSync.isSdReady();
  gUiState.alerts            = alerts;
  gUiState.diagGpsChars      = gNav.gpsCharsProcessed();
  gUiState.diagSyncOkCount   = gSync.syncSuccessCount();
  gUiState.diagSyncFailCount = gSync.consecutiveFailures();
  gUiState.diagWifiActive    = (WiFi.getMode() != WIFI_OFF);
  strncpy(gUiState.diagLastSyncErr, gSync.lastError(), sizeof(gUiState.diagLastSyncErr) - 1);
  gUiState.diagLastSyncErr[sizeof(gUiState.diagLastSyncErr) - 1] = '\0';
}

NavSolution computeActiveNavSolution() {
  double tgtLat = 0.0, tgtLon = 0.0;
  bool tgtValid = false;
  getActiveTargetCoords(tgtLat, tgtLon, tgtValid);
  Spot target{};
  target.latitude  = tgtLat;
  target.longitude = tgtLon;
  target.current   = gBundle.conditions.current;
  return gNav.computeNavSolution(target);
}

void syncHotspotSelectionFromCursor() {
  if (gUiState.screen != MSCR_HOTSPOTS) return;
  uint8_t idxBuf[MAX_RUNTIME_CELLS];
  const uint8_t cnt = gMarineStore.buildFilteredList(
      gUiState.filterMode, gNav.gps().latitude, gNav.gps().longitude, idxBuf, MAX_RUNTIME_CELLS);
  if (cnt > 0) {
    gUiState.filteredCursor  = gUiState.filteredCursor % cnt;
    gUiState.selectedCellIdx = idxBuf[gUiState.filteredCursor];
  }
}

void triggerWifiSyncWorkflow() {
  gUiState.screen = MSCR_HARBOUR_SYNC;
  if (!gSync.isSyncRunning()) {
    gSync.startAsyncSync(gSettings);
    gChartUi.showToast("SYNC", "Background Wi-Fi sync started", MTOAST_INFO, 1800UL);
  }
}
#else
GarminUI   gUi;
UiPage     gPage         = PAGE_COMPASS_NAV;
ColorTheme gTheme        = THEME_DAY;
size_t     gSelectedSpot = 0;
bool       gTargetLocked = false;

void triggerWifiSyncWorkflow() {
  gSync.syncOverWifi(gBundle, [](const SyncProgress& sp) {
    gUi.renderSyncOverlay(gTheme, sp);
  }, &gSettings);

  if (gSelectedSpot >= gBundle.spotCount) {
    gSelectedSpot = 0;
    gTargetLocked = false;
  }
  delay(1400);
}
#endif

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n=== MatsyaAI Marine Chartplotter Boot ===");

  // Power off Wi-Fi and Bluetooth radios immediately on boot for offshore battery endurance
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);
  btStop();

  // Initialize strict FreeRTOS SPI mutex & pull both TFT_CS (15) and SD_CS (5) HIGH first
  initSpiBusArbitration();

  gBtnPrev.begin();
  gBtnNext.begin();
  gBtnLock.begin();
  gBtnPage.begin();

#if MATSYA_USE_CHARTPLOTTER_V2
  SettingsStore::load(gSettings);
  gMarineStore.initFromEmbeddedFallback();
  applyLoadedSettings();
  gChartUi.begin(gUiState.theme);
  gSync.begin(gBundle);
  gNav.setMagneticDeclination(gSettings.magDeclinationDeg);
  gNav.setMaxHdopWarning(gSettings.maxHdopWarn);
  gNav.begin();
  gMarineFeatures.begin(gSync.isSdReady(), gSettings.anchorRadiusM);
  refreshUiAlertFlags();
  gChartUi.render(gUiState, gBundle, gNav.gps(), gNav.compass(), computeActiveNavSolution(), gSyncProgress);
#else
  gUi.begin();
  gUi.showBootSplash("Loading /marine_data.json & sensors...");

  gSync.begin(gBundle);
  gNav.begin();

  // Default selection to highest-confidence Maharashtra spot loaded from SD/fallback
  size_t bestIdx = 0;
  for (size_t i = 1; i < gBundle.spotCount; ++i) {
    if (gBundle.spots[i].confidencePct > gBundle.spots[bestIdx].confidencePct) {
      bestIdx = i;
    }
  }
  gSelectedSpot = bestIdx;
#endif
  gLastRenderMs = 0;
}

void loop() {
  // 1. Poll GNSS UART2 & MLX90393 I2C continuously
  gNav.update();

  bool forceRedraw = false;

#if MATSYA_USE_CHARTPLOTTER_V2
  gMarineFeatures.update(gNav.gps(), gSync.isSdReady(), millis());
  // 1b. Poll non-blocking FreeRTOS sync worker & configurable backoff auto-sync
  bool syncDoneOk = false;
  if (gSync.pollAsyncSync(gBundle, gSyncProgress, syncDoneOk)) {
    refreshUiAlertFlags();
    gChartUi.showToast(
        syncDoneOk ? "SYNC OK" : "SYNC FAIL",
        syncDoneOk ? "Marine bundle updated" : gSync.lastError(),
        syncDoneOk ? MTOAST_INFO : MTOAST_WARN,
        3000UL);
    forceRedraw = true;
  } else if (gSettings.autoSyncEnabled && gSettings.wifiSsid[0] != '\0' && !gSync.isSyncRunning()) {
    const uint16_t expShift = (gSync.consecutiveFailures() > 3) ? 3 : gSync.consecutiveFailures();
    uint32_t waitMin = static_cast<uint32_t>(gSettings.syncRetryMin) << expShift;
    if (waitMin > 240UL) waitMin = 240UL;
    const uint32_t waitMs = waitMin * 60000UL;
    if ((millis() - gSync.lastAttemptMs()) >= waitMs) {
      gSync.startAsyncSync(gSettings);
    }
  }
#endif

  // 2. Poll all 4 debounced tactile switches
  const ButtonEvent evPrev = pollButton(gBtnPrev, false, BTN_LONG_CTX_MS);
  const ButtonEvent evNext = pollButton(gBtnNext, false, BTN_LONG_CTX_MS);
  const ButtonEvent evLock = pollButton(gBtnLock, false, BTN_LONG_CAL_MS);
  const ButtonEvent evPage = pollButton(gBtnPage, true, BTN_LONG_SYNC_MS);

#if MATSYA_USE_CHARTPLOTTER_V2
  uint8_t pressedMask = 0;
  if (gBtnPrev.stablePressed) pressedMask |= 0x01;
  if (gBtnNext.stablePressed) pressedMask |= 0x02;
  if (gBtnLock.stablePressed) pressedMask |= 0x04;
  if (gBtnPage.stablePressed) pressedMask |= 0x08;
  if (pressedMask != 0) {
    gUiState.activeBtnMask    = pressedMask;
    gUiState.activeBtnUntilMs = millis() + 200UL;
    forceRedraw = true;
  }

  const bool calNow = gNav.isCalibrating();
  if (gWasCalibrating && !calNow && gUiState.screen == MSCR_COMPASS_CAL) {
    gUiState.screen = MSCR_COMPASS_NAV;
    gChartUi.showToast("COMPASS", gNav.compass().calibrated ? "Calibration saved to NVS" : "Cal finished (low span)", MTOAST_INFO);
    forceRedraw     = true;
  }
  gWasCalibrating = calNow;

  if (calNow) {
    if (evLock.shortPress) {
      gNav.cancelCompassCalibration();
      gUiState.screen = MSCR_COMPASS_NAV;
      gChartUi.showToast("COMPASS", "Calibration cancelled", MTOAST_WARN);
      forceRedraw     = true;
    }
  } else {
    // Simultaneous PREV + NEXT >= 1.5s triggers NVS-persisted Man Overboard (MOB)
    static uint32_t gComboMobStartMs = 0;
    static bool     gComboMobFired   = false;
    const uint32_t  nowComboMs       = millis();
    if (gBtnPrev.stablePressed && gBtnNext.stablePressed) {
      if (gComboMobStartMs == 0) {
        gComboMobStartMs = nowComboMs;
      } else if (!gComboMobFired && (nowComboMs - gComboMobStartMs >= 1500UL)) {
        gComboMobFired = true;
        gMarineFeatures.triggerMob(gNav.gps(), nowComboMs);
        gUiState.activeOverlay = MOVL_MOB;
        gUiState.overlayCursor = 0;
        gChartUi.showToast("MAN OVERBOARD", "MOB locked to NVS!", MTOAST_CRIT, 3500UL);
        forceRedraw = true;
      }
    } else if (!gBtnPrev.stablePressed && !gBtnNext.stablePressed) {
      gComboMobStartMs = 0;
      gComboMobFired   = false;
    }

    if (!gComboMobFired) {
      if (evPrev.shortPress) {
        if (gUiState.activeOverlay == MOVL_MOB) {
          gUiState.activeOverlay = MOVL_NONE;
          gUiState.screen        = MSCR_MARINE_CHART;
        } else if (gUiState.activeOverlay == MOVL_ANCHOR) {
          gMarineFeatures.adjustAnchorRadius(-10.0f);
          gSettings.anchorRadiusM = gMarineFeatures.anchor().radiusM;
          gUiState.settingsDirty  = true;
        } else {
          MatsyaChartplotterUI::handleKey(gUiState, MKEY_PREV, gBundle.spotCount);
          syncHotspotSelectionFromCursor();
        }
        forceRedraw = true;
      }
      if (evPrev.longHoldCtx) {
        if (gUiState.activeOverlay == MOVL_MARINE_TOOLS && (gUiState.toolsTab % 3) == 0) {
          uint8_t usedIdx[MAX_WAYPOINTS];
          uint8_t usedCnt = 0;
          for (uint8_t i = 0; i < MAX_WAYPOINTS; ++i) {
            if (gMarineFeatures.waypointAt(i)) usedIdx[usedCnt++] = i;
          }
          const uint8_t totalRows = 1 + usedCnt;
          const uint8_t cur = gUiState.overlayCursor % totalRows;
          if (cur > 0 && gMarineFeatures.deleteWaypoint(usedIdx[cur - 1], gSync.isSdReady())) {
            gUiState.overlayCursor = 0;
            gChartUi.showToast("WAYPOINT", "Deleted from NVS", MTOAST_WARN, 1400UL);
          }
        } else {
          MatsyaChartplotterUI::handleKey(gUiState, MKEY_LONG_PREV, gBundle.spotCount);
          if (gUiState.screen == MSCR_MARINE_CHART && gUiState.activeOverlay == MOVL_NONE) {
            static const char* const kZoomNames[3] = { "Z1 Full Coast", "Z2 Regional 25km", "Z3 Local 10km" };
            gChartUi.showToast("CHART ZOOM", kZoomNames[gUiState.chartZoomIdx % 3], MTOAST_INFO, 1400UL);
          } else if (gUiState.screen == MSCR_HOTSPOTS && gUiState.activeOverlay == MOVL_NONE) {
            syncHotspotSelectionFromCursor();
            gChartUi.showToast("FILTER", MarineRuntimeStore::filterLabel(gUiState.filterMode), MTOAST_INFO, 1400UL);
          }
        }
        forceRedraw = true;
      }
      if (evNext.shortPress) {
        if (gUiState.activeOverlay == MOVL_MOB) {
          gUiState.activeOverlay = MOVL_NONE;
          gUiState.screen        = MSCR_COMPASS_NAV;
        } else if (gUiState.activeOverlay == MOVL_ANCHOR) {
          gMarineFeatures.adjustAnchorRadius(10.0f);
          gSettings.anchorRadiusM = gMarineFeatures.anchor().radiusM;
          gUiState.settingsDirty  = true;
        } else if (gUiState.activeOverlay == MOVL_MARINE_TOOLS && (gUiState.toolsTab % 3) == 1) {
          gUiState.toolsTab = 2;
          gUiState.overlayCursor = 0;
        } else {
          MatsyaChartplotterUI::handleKey(gUiState, MKEY_NEXT, gBundle.spotCount);
          syncHotspotSelectionFromCursor();
        }
        forceRedraw = true;
      }
      if (evNext.longHoldCtx) {
        if (gUiState.activeOverlay == MOVL_SAFETY) {
          gSafetyGate.acknowledgeAll();
          gChartUi.showToast("SAFETY", "All alerts acknowledged", MTOAST_INFO, 1500UL);
        } else {
          MatsyaChartplotterUI::handleKey(gUiState, MKEY_LONG_NEXT, gBundle.spotCount);
          if (gUiState.screen == MSCR_MARINE_CHART && gUiState.activeOverlay == MOVL_NONE) {
            if (!gUiState.panMode) {
              gUiState.selectedCellIdx = static_cast<uint8_t>(
                  gMarineStore.findNearestCell(gNav.gps().latitude, gNav.gps().longitude));
            }
            gChartUi.showToast("MAP", gUiState.panMode ? "Pan mode ON" : "Centered on Boat", MTOAST_INFO, 1500UL);
          } else if (gUiState.screen == MSCR_HOTSPOTS && gUiState.activeOverlay == MOVL_NONE) {
            syncHotspotSelectionFromCursor();
            gChartUi.showToast("FILTER", MarineRuntimeStore::filterLabel(gUiState.filterMode), MTOAST_INFO, 1400UL);
          }
        }
        forceRedraw = true;
      }
      if (evLock.shortPress) {
        if (gUiState.activeOverlay == MOVL_SAFETY) {
          gSafetyGate.acknowledgeHighest();
          gChartUi.showToast("SAFETY", "Alert acknowledged", MTOAST_INFO, 1400UL);
        } else if (gUiState.activeOverlay == MOVL_MOB) {
          if (gMarineFeatures.mob().active) {
            gMarineFeatures.clearMob();
            gChartUi.showToast("MOB", "MOB cleared", MTOAST_INFO, 1500UL);
          } else {
            gMarineFeatures.triggerMob(gNav.gps(), millis());
            gChartUi.showToast("MOB", "MOB marked to NVS!", MTOAST_CRIT, 2200UL);
          }
        } else if (gUiState.activeOverlay == MOVL_ANCHOR) {
          if (gMarineFeatures.anchor().active) {
            gMarineFeatures.stopAnchorWatch();
            gChartUi.showToast("ANCHOR", "Anchor watch stopped", MTOAST_INFO, 1500UL);
          } else if (gMarineFeatures.startAnchorWatch(gNav.gps(), gSettings.anchorRadiusM, millis())) {
            gChartUi.showToast("ANCHOR", "Anchor watch armed", MTOAST_INFO, 1600UL);
          } else {
            gChartUi.showToast("ANCHOR", "Need valid GPS fix!", MTOAST_WARN, 1800UL);
          }
        } else if (gUiState.activeOverlay == MOVL_MARINE_TOOLS) {
          const uint8_t tab = gUiState.toolsTab % 3;
          if (tab == 0) {
            uint8_t usedIdx[MAX_WAYPOINTS];
            uint8_t usedCnt = 0;
            for (uint8_t i = 0; i < MAX_WAYPOINTS; ++i) {
              if (gMarineFeatures.waypointAt(i)) usedIdx[usedCnt++] = i;
            }
            const uint8_t totalRows = 1 + usedCnt;
            const uint8_t cur = gUiState.overlayCursor % totalRows;
            if (cur == 0) {
              const int8_t added = gMarineFeatures.addWaypointAtBoat(gNav.gps(), "WPT", gSync.isSdReady());
              gChartUi.showToast("WAYPOINT", (added >= 0) ? "Boat pos marked!" : "All 16 slots full", (added >= 0) ? MTOAST_INFO : MTOAST_WARN, 1500UL);
            } else {
              const uint8_t slot = usedIdx[cur - 1];
              const int8_t curAct = gMarineFeatures.activeWaypointIndex();
              gMarineFeatures.selectWaypoint((curAct == static_cast<int8_t>(slot)) ? -1 : static_cast<int8_t>(slot));
              gUiState.targetLocked = true;
              gChartUi.showToast("WAYPOINT", (curAct == static_cast<int8_t>(slot)) ? "Reverted to PFZ Cell" : "Target set to Waypoint", MTOAST_INFO, 1500UL);
            }
          } else if (tab == 1) {
            gMarineFeatures.clearTrackAndTrip(gSync.isSdReady());
            gChartUi.showToast("TRIP", "Trip & track reset", MTOAST_INFO, 1500UL);
          } else {
            const uint8_t hIdx = gUiState.overlayCursor % LANDING_CENTRE_COUNT;
            GpsFix fakeHarbour = gNav.gps();
            fakeHarbour.latitude = kLandingCentres[hIdx].lat;
            fakeHarbour.longitude = kLandingCentres[hIdx].lon;
            fakeHarbour.valid = true;
            gMarineFeatures.addWaypointAtBoat(fakeHarbour, "HBR", gSync.isSdReady());
            gUiState.targetLocked = true;
            gUiState.activeOverlay = MOVL_NONE;
            gUiState.screen = MSCR_COMPASS_NAV;
            gChartUi.showToast("HARBOUR", kLandingCentres[hIdx].name, MTOAST_INFO, 1600UL);
          }
        } else if (gUiState.activeOverlay == MOVL_DIAGNOSTICS) {
          gUiState.overlayCursor = (gUiState.overlayCursor + 1) % 2;
        } else if (gUiState.screen == MSCR_HARBOUR_SYNC) {
          triggerWifiSyncWorkflow();
        } else if (gUiState.screen == MSCR_COMPASS_CAL) {
          gNav.startCompassCalibration();
          gChartUi.showToast("COMPASS", "Rotate figure-8 for 10s", MTOAST_INFO, 1800UL);
        } else if (gUiState.activeOverlay == MOVL_NONE &&
                   gUiState.screen == MSCR_DISPLAY_SYS &&
                   gUiState.sysCursor == 19) {
          gMarineFeatures.triggerMob(gNav.gps(), millis());
          gUiState.activeOverlay = MOVL_MOB;
          gUiState.overlayCursor = 0;
          gChartUi.showToast("MAN OVERBOARD", "MOB locked to NVS!", MTOAST_CRIT, 3200UL);
        } else {
          const MatsyaScreen prevScreen = gUiState.screen;
          const bool prevPan = gUiState.panMode;
          if (gUiState.screen == MSCR_HOTSPOTS) {
            syncHotspotSelectionFromCursor();
          }
          MatsyaChartplotterUI::handleKey(gUiState, MKEY_LOCK, gBundle.spotCount);
          if (prevScreen == MSCR_APP_GRID && gUiState.screen == MSCR_COMPASS_CAL) {
            gNav.startCompassCalibration();
          } else if (prevScreen == MSCR_MARINE_CHART && !prevPan) {
            gChartUi.showToast("TARGET", gUiState.targetLocked ? "Target cell LOCKED" : "Target UNLOCKED", MTOAST_INFO, 1200UL);
          }
        }
        forceRedraw = true;
      }
      if (evLock.longHoldCal) {
        gNav.startCompassCalibration();
        MatsyaChartplotterUI::handleKey(gUiState, MKEY_LONG_CAL, gBundle.spotCount);
        forceRedraw = true;
      }
      if (evPage.shortPress) {
        MatsyaChartplotterUI::handleKey(gUiState, MKEY_PAGE, gBundle.spotCount);
        forceRedraw = true;
      }
      if (evPage.doublePress) {
        MatsyaChartplotterUI::handleKey(gUiState, MKEY_DOUBLE_THEME, gBundle.spotCount);
        const char* tName = (gUiState.theme == MATSYA_THEME_LIGHT) ? "DAY THEME"
                          : ((gUiState.theme == MATSYA_THEME_DARK) ? "NIGHT THEME" : "RED NIGHT THEME");
        gChartUi.showToast("DISPLAY", tName, MTOAST_INFO, 1500UL);
        forceRedraw = true;
      }
      if (evPage.longHoldSync) {
        triggerWifiSyncWorkflow();
        forceRedraw = true;
      }
    }
  }

  persistDirtySettings();

  const uint32_t intervalMs = calNow ? 80UL : 140UL;
  const uint32_t now        = millis();
  if (forceRedraw || (now - gLastRenderMs) >= intervalMs) {
    gLastRenderMs = now;
    refreshUiAlertFlags();
    const NavSolution activeSol = computeActiveNavSolution();
    if (gUiState.selectedCellIdx != gLastArrivalCell) {
      gLastArrivalCell  = gUiState.selectedCellIdx;
      gArrivedToastSent = false;
    }
    if (gNav.gps().valid && gUiState.targetLocked && activeSol.valid && activeSol.distanceMeters <= 250.0f) {
      if (!gArrivedToastSent) {
        gChartUi.showToast("ARRIVED", "Within 250m of target cell", MTOAST_INFO, 3500UL);
        gArrivedToastSent = true;
      }
    } else if (activeSol.distanceMeters > 400.0f) {
      gArrivedToastSent = false;
    }
    gChartUi.render(gUiState, gBundle, gNav.gps(), gNav.compass(), activeSol, gSyncProgress);
  }
#else
  if (gNav.isCalibrating()) {
    if (evLock.shortPress) {
      gNav.cancelCompassCalibration();
      forceRedraw = true;
    }
  } else {
    if (evPrev.shortPress && !gTargetLocked && gBundle.spotCount > 0) {
      gSelectedSpot = (gSelectedSpot == 0) ? (gBundle.spotCount - 1) : (gSelectedSpot - 1);
      forceRedraw   = true;
    }
    if (evNext.shortPress && !gTargetLocked && gBundle.spotCount > 0) {
      gSelectedSpot = (gSelectedSpot + 1) % gBundle.spotCount;
      forceRedraw   = true;
    }

    if (evLock.shortPress && gBundle.spotCount > 0) {
      gTargetLocked = !gTargetLocked;
      forceRedraw   = true;
    }
    if (evLock.longHoldCal) {
      gNav.startCompassCalibration();
      forceRedraw = true;
    }

    if (evPage.shortPress) {
      gPage       = static_cast<UiPage>((static_cast<uint8_t>(gPage) + 1) % PAGE_COUNT);
      forceRedraw = true;
    }
    if (evPage.doublePress) {
      gTheme      = (gTheme == THEME_DAY) ? THEME_NIGHT : THEME_DAY;
      forceRedraw = true;
    }
    if (evPage.longHoldSync) {
      triggerWifiSyncWorkflow();
      forceRedraw = true;
    }
  }

  const uint32_t intervalMs = gNav.isCalibrating() ? 50UL : 100UL;
  const uint32_t now        = millis();
  if (forceRedraw || (now - gLastRenderMs) >= intervalMs) {
    gLastRenderMs = now;
    NavSolution sol;
    if (gBundle.spotCount > 0 && gSelectedSpot < gBundle.spotCount) {
      sol = gNav.computeNavSolution(gBundle.spots[gSelectedSpot]);
    }
    gUi.renderFrame(
        gPage,
        gTheme,
        gNav.gps(),
        gNav.compass(),
        gBundle,
        gSelectedSpot,
        gTargetLocked,
        sol,
        gSync.isSdReady());
  }
#endif

  delay(5);
}
