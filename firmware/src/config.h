#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

// ============================================================================
// MatsyaAI Hardware Pin Mapping — DOIT ESP32 DEVKIT V1 (30-Pin, 3.3V Logic)
// ============================================================================

// Hardware VSPI Bus (Shared between ILI9341 TFT and MicroSD Card Reader)
constexpr uint8_t PIN_SPI_MOSI = 23;
constexpr uint8_t PIN_SPI_MISO = 19;
constexpr uint8_t PIN_SPI_SCK  = 18;

// 2.8" ST7789 SPI TFT (240x320, Non-Touch; LED tied to 3.3V)
constexpr uint8_t PIN_TFT_CS  = 15;
constexpr uint8_t PIN_TFT_DC  = 2;
constexpr uint8_t PIN_TFT_RST = 4;

#ifndef MATSYA_TFT_INVERT
#define MATSYA_TFT_INVERT 0
#endif
#ifndef MATSYA_USE_CHARTPLOTTER_V2
#define MATSYA_USE_CHARTPLOTTER_V2 1
#endif

// Onboard TFT MicroSD Slot (FAT32, up to 32GB)
constexpr uint8_t PIN_SD_CS = 5;

// GNSS Receiver (u-blox NEO-6M / NEO-M10N) on Hardware UART2
constexpr uint8_t  PIN_GPS_RX = 16;  // ESP32 RX2 <- GPS TX
constexpr uint8_t  PIN_GPS_TX = 17;  // ESP32 TX2 -> GPS RX
constexpr uint32_t GPS_BAUD   = 9600;

// 3-Axis Magnetometer (SmartElex MLX90393) on Hardware I2C
constexpr uint8_t PIN_I2C_SDA             = 21;
constexpr uint8_t PIN_I2C_SCL             = 22;
constexpr uint8_t MLX90393_DEFAULT_I2C_ADDR = 0x0C;

// 4 Tactile Navigation Buttons (INPUT_PULLUP, Active LOW)
constexpr uint8_t PIN_BTN_PREV      = 32;  // Previous spot / Scroll up
constexpr uint8_t PIN_BTN_NEXT      = 33;  // Next spot / Scroll down
constexpr uint8_t PIN_BTN_LOCK      = 25;  // Short: Lock/Unlock target | Long (>=2.5s): Compass Cal
constexpr uint8_t PIN_BTN_PAGE_SYNC = 26;  // Short: Page | Double: Day/Night | Long (>=3.0s): Wi-Fi Sync

// ============================================================================
// Operational Constants & Maharashtra Defaults
// ============================================================================
constexpr float    MAG_DECLINATION_DEG     = -0.5f;     // Maharashtra West Coast magnetic declination (W)
constexpr int16_t  IST_OFFSET_MINUTES      = 330;       // UTC +05:30 (Indian Standard Time)
constexpr uint32_t SD_SPI_FREQ_HZ          = 4000000;   // Conservative 4 MHz SD clock for breadboard/cable reliability
constexpr size_t   MAX_SPOTS               = 24;
constexpr float    DEFAULT_CRUISE_KNOTS    = 6.0f;      // Fallback boat cruise speed for vector drift triangle when anchored
constexpr float    KNOTS_TO_KMH            = 1.852f;
#if MATSYA_USE_PLOTTER
constexpr uint32_t COMPASS_CAL_DURATION_MS = 60000;     // long enough to turn the boat in a full circle
#else
constexpr uint32_t COMPASS_CAL_DURATION_MS = 10000;     // 10-second figure-eight calibration window
#endif

// Button Gesture Timings (ms)
constexpr uint32_t BTN_DEBOUNCE_MS         = 35;
constexpr uint32_t BTN_DOUBLE_CLICK_MS     = 380;
constexpr uint32_t BTN_LONG_CTX_MS         = 900;   // Context long-press (PREV/NEXT)
constexpr uint32_t BTN_SHORT_MAX_MS        = 1500;
constexpr uint32_t BTN_LONG_CAL_MS         = 2500;
constexpr uint32_t BTN_LONG_SYNC_MS        = 3000;

constexpr const char* FIRMWARE_VERSION      = "3.0.0";
constexpr const char* BUNDLE_SCHEMA_VERSION = "2.0";

// Optional local-only credentials override (gitignored secrets.h) or NVS settings
#if defined(__has_include)
#if __has_include("secrets.h")
#include "secrets.h"
#endif
#endif

// Ranking of the recommended fishing spot; the formula is in plotter/recommend.h.
#ifndef MATSYA_RANK_STRENGTH
#define MATSYA_RANK_STRENGTH 1.0f  // weight of the predicted probability (exponent; 0 ignores it)
#endif
#ifndef MATSYA_RANK_NEAR
#define MATSYA_RANK_NEAR 1.0f  // weight of being near (exponent; 0 ignores it)
#endif
#ifndef MATSYA_RANK_HALF_KM
#define MATSYA_RANK_HALF_KM 25.0f  // a spot this far away counts half
#endif
#ifndef MATSYA_RANK_MAX_KM
#define MATSYA_RANK_MAX_KM 60.0f  // further away is not "nearby"
#endif
#ifndef MATSYA_RANK_LAND_FACTOR
#define MATSYA_RANK_LAND_FACTOR 0.5f  // land on the straight line there
#endif
#ifndef MATSYA_RANK_KEEP
#define MATSYA_RANK_KEEP 1.1f  // another spot must be this much better to take over
#endif
#ifndef MATSYA_RANK_MIN_TIER
#define MATSYA_RANK_MIN_TIER 1  // 0 also allows the model's "trace" cells
#endif

// Arrival at a destination; the rule is in plotter/expedition.h.
#ifndef MATSYA_ARRIVE_M
#define MATSYA_ARRIVE_M 120.0f  // this close is "there"
#endif
#ifndef MATSYA_ARRIVE_FIXES
#define MATSYA_ARRIVE_FIXES 5  // good GPS positions in a row (about one a second)
#endif
#ifndef MATSYA_HOME_NEAR_M
#define MATSYA_HOME_NEAR_M 1000.0f  // a trip started this close to HOME started from HOME
#endif

// Maritime boundaries and zones; the rules are in plotter/limits.h.
#ifndef MATSYA_LIMIT_INTL_M
#define MATSYA_LIMIT_INTL_M 18520.0f  // warn this far before the line with Pakistan (10 NM)
#endif
#ifndef MATSYA_LIMIT_EEZ_M
#define MATSYA_LIMIT_EEZ_M 9260.0f  // before the 200 NM limit (5 NM)
#endif
#ifndef MATSYA_LIMIT_ZONE_M
#define MATSYA_LIMIT_ZONE_M 1000.0f  // before a protected or regulated zone
#endif
#ifndef MATSYA_LIMIT_AHEAD_MIN
#define MATSYA_LIMIT_AHEAD_MIN 10  // also warn when this course reaches it within so many minutes
#endif
#ifndef MATSYA_LIMIT_FIXES
#define MATSYA_LIMIT_FIXES 3  // good GPS positions in a row before a side changes
#endif
#ifndef MATSYA_LIMIT_HYST_LINE_M
#define MATSYA_LIMIT_HYST_LINE_M 200.0f  // come back this far over a line before it counts as left
#endif
#ifndef MATSYA_LIMIT_HYST_ZONE_M
#define MATSYA_LIMIT_HYST_ZONE_M 60.0f  // the same for a zone
#endif
#ifndef MATSYA_LIMIT_MAX_AGE_DAYS
#define MATSYA_LIMIT_MAX_AGE_DAYS 365  // older boundary data is marked as old
#endif

#ifndef MATSYA_WIFI_SSID
#define MATSYA_WIFI_SSID ""
#endif
#ifndef MATSYA_WIFI_PASS
#define MATSYA_WIFI_PASS ""
#endif
#ifndef MATSYA_SYNC_URL
#define MATSYA_SYNC_URL "https://192.168.43.1:8000/api/v1/marine_bundle"
#endif

constexpr const char* SD_BUNDLE_PATH     = "/marine_data.json";
constexpr const char* SD_BUNDLE_TMP_PATH = "/marine_data.tmp";
constexpr const char* NVS_MAG_NAMESPACE  = "matsya_mlx";

// ============================================================================
// Core Marine & Navigation Data Structures
// ============================================================================

struct OceanCurrent {
  float speedKnots = 0.0f;
  float dirDeg     = 0.0f;  // Direction current is flowing TOWARDS ("set", deg True)
  char  cardinal[4] = "N";
};

struct Spot {
  char         id[8]          = "Z00";
  char         name[24]       = "Unknown";
  char         species[16]    = "MIXED";
  double       latitude       = 0.0;
  double       longitude      = 0.0;
  uint8_t      confidencePct  = 0;        // 0..100
  float        sstC           = 0.0f;
  bool         thermalFront   = false;
  float        depthM         = 0.0f;
  OceanCurrent current;
};

struct DistrictCondition {
  char  name[12];
  float waveM;
  float windKmh;
  bool  valid;
};

struct SeaConditions {
  float        sstC            = 0.0f;
  bool         thermalFront    = false;
  OceanCurrent current;
  float        waveHeightM     = 0.0f;
  float        wavePeriodS     = 0.0f;
  float        windSpeedKnots  = 0.0f;
  char         windDir[4]      = "NW";
  char         tideState[16]   = "UNAVAILABLE";
  char         optimalWindow[24] = "UNAVAILABLE";
  char         safetyStatus[16]  = "NO_WARN_DATA";
  bool         hasLiveWave     = false;
  bool         hasLiveWind     = false;
  bool         hasLiveSst      = false;
  bool         hasLiveCurrent  = false;
  bool         hasCachedSnapshot = false;
  bool         isStale         = true;
  char         forecastTime[24]   = "UNAVAILABLE";
  char         validUntil[24]     = "UNAVAILABLE";
  char         sunriseIst[12]     = "UNAVAILABLE";
  char         sunsetIst[12]      = "UNAVAILABLE";
  char         advisorySource[28] = "NONE";
  DistrictCondition districts[5];
};

// spots[] of the bundle: places the server names itself. Today these are its best model cells.
constexpr size_t MAX_NAMED_SPOTS = 24;
struct RuntimeNamedSpot {
  char    id[8];
  char    name[24];
  float   lat;
  float   lon;
  float   depthM;         // 0 = not supplied
  uint8_t confidencePct;  // as supplied
};

// Dates and origin of the fishing predictions in gMarineStore. UTC epochs, 0 = not known.
struct SpotMeta {
  uint32_t predictedAt = 0;      // when the model ran
  uint32_t pfzIssued   = 0;      // INCOIS advisory date
  uint32_t pfzUntil    = 0;      // INCOIS advisory validity
  uint32_t syncedAt    = 0;      // when this device received them
  bool     inputsStale = false;  // the model itself reports old input data
  bool     synced      = false;  // false = the copy built into the firmware
  uint32_t generatedAt = 0;      // when the server made the package
  uint16_t cellsSent   = 0;      // how many the package held; more than stored means no room or bad positions
  uint16_t zonesSent   = 0;
  uint32_t chlAt       = 0;      // when the satellite saw the chlorophyll
  char     schema[8]   = "";     // schema_version of the package
  char     model[28]   = "";     // provenance.model_version
  char     mode[24]    = "";     // provenance.prediction_mode, e.g. seasonal_climatology
};

struct MarineBundle {
  SpotMeta      spotMeta;
  bool          loaded          = false;
  char          generatedAt[28] = "EMBEDDED FALLBACK";
  char          region[24]      = "Maharashtra Coast";
  char          schemaVersion[12] = "2.0";
  char          source[48]      = "EMBEDDED_FALLBACK";
  uint32_t      bundleBytes     = 0;
  uint32_t      syncedAtEpoch   = 0;
  bool          fromSd          = false;
  bool          fromNvs         = false;
  bool          fromWifi        = false;
  SeaConditions conditions;
  Spot          spots[MAX_SPOTS];
  size_t        spotCount       = 0;
  RuntimeNamedSpot named[MAX_NAMED_SPOTS] = {};
  uint8_t       namedCount      = 0;
};

struct GpsFix {
  bool     valid         = false;
  double   latitude      = 18.8950;  // Default Mumbai/Alibaug fallback reference when indoors
  double   longitude     = 72.7650;
  float    sogKnots      = 0.0f;     // Speed Over Ground (knots)
  float    cogDeg        = 0.0f;     // Course Over Ground (deg True)
  float    altitudeM     = 0.0f;
  bool     altitudeValid = false;
  uint8_t  satellites    = 0;
  float    hdop          = 99.9f;
  uint16_t year          = 2026;
  uint8_t  month         = 11;
  uint8_t  day           = 28;
  uint8_t  utcHour       = 0;
  uint8_t  utcMinute     = 30;
  uint8_t  utcSecond     = 0;
  uint8_t  hourIst       = 6;
  uint8_t  minuteIst     = 0;
  uint8_t  secondIst     = 0;
  bool     timeValid     = false;
  uint32_t lastUpdateMs  = 0;
  uint32_t ageMs         = 0;
  bool     positionJump  = false;
  bool     hdopDegraded  = false;
};

struct CompassState {
  bool    sensorReady     = false;
  uint8_t i2cAddr         = 0x00;
  bool    calibrated      = false;
  bool    calibrating     = false;
  uint8_t calProgressPct  = 0;
  float   magneticHeading = 0.0f;
  float   trueHeading     = 0.0f;  // Magnetic heading + MAG_DECLINATION_DEG (-0.5 deg)
  int16_t rawX            = 0;
  int16_t rawY            = 0;
  int16_t rawZ            = 0;
};

struct NavSolution {
  bool  valid                    = false;
  float distanceMeters           = 0.0f;
  float trueBearingDeg           = 0.0f;
  float relativeSteeringDeg      = 0.0f;  // Target bearing - vessel true heading (-180..+180)
  float driftCompensatedHeading  = 0.0f;  // True heading steered to cancel current set
  float driftCompensatedSteerDeg = 0.0f;  // Relative steering angle with current compensation
  float currentDriftAngleDeg     = 0.0f;  // Signed crab angle applied
  float etaMinutes               = -1.0f; // < 0 when SOG too low (< 0.3 kt)
};

enum UiPage : uint8_t {
  PAGE_COMPASS_NAV = 0,
  PAGE_RADAR_PLOT  = 1,
  PAGE_CONDITIONS  = 2,
  PAGE_COUNT       = 3,
};

enum ColorTheme : uint8_t {
  THEME_DAY   = 0,
  THEME_NIGHT = 1,
};

struct SyncProgress {
  bool    active    = false;
  bool    success   = false;
  uint8_t pct       = 0;
  char    stage[28] = "IDLE";
  char    detail[40] = "";
};

// ============================================================================
// Strict VSPI Bus Arbitration Between ILI9341 TFT (CS=15) & MicroSD (CS=5)
// ============================================================================
#ifdef ARDUINO
enum SpiDevice : uint8_t {
  SPI_DEV_NONE = 0,
  SPI_DEV_TFT  = 1,
  SPI_DEV_SD   = 2,
};

inline SemaphoreHandle_t& spiBusMutex() {
  static SemaphoreHandle_t mtx = nullptr;
  return mtx;
}

inline void initSpiBusArbitration() {
  pinMode(PIN_TFT_CS, OUTPUT);
  digitalWrite(PIN_TFT_CS, HIGH);
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  if (spiBusMutex() == nullptr) {
    spiBusMutex() = xSemaphoreCreateRecursiveMutex();
  }
}

class SpiBusGuard {
public:
  explicit SpiBusGuard(SpiDevice dev, uint32_t timeoutMs = 2000)
      : _acquired(false) {
    SemaphoreHandle_t mtx = spiBusMutex();
    if (mtx != nullptr) {
      _acquired = (xSemaphoreTakeRecursive(mtx, pdMS_TO_TICKS(timeoutMs)) == pdTRUE);
    } else {
      _acquired = true;
    }
    // Always deselect the opposite CS line before asserting or starting a transaction
    if (dev == SPI_DEV_TFT) {
      digitalWrite(PIN_SD_CS, HIGH);
    } else if (dev == SPI_DEV_SD) {
      digitalWrite(PIN_TFT_CS, HIGH);
    } else {
      digitalWrite(PIN_TFT_CS, HIGH);
      digitalWrite(PIN_SD_CS, HIGH);
    }
  }

  ~SpiBusGuard() {
    digitalWrite(PIN_TFT_CS, HIGH);
    digitalWrite(PIN_SD_CS, HIGH);
    SemaphoreHandle_t mtx = spiBusMutex();
    if (_acquired && mtx != nullptr) {
      xSemaphoreGiveRecursive(mtx);
    }
  }

  bool acquired() const { return _acquired; }

  SpiBusGuard(const SpiBusGuard&) = delete;
  SpiBusGuard& operator=(const SpiBusGuard&) = delete;

private:
  bool _acquired;
};
#endif
