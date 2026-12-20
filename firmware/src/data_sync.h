#pragma once

#include "plotter/wifi_list.h"
#include "config.h"
#include "marine_store.h"
#include "settings_store.h"

#ifdef ARDUINO

#include <functional>
#include <WiFiClient.h>

using SyncProgressCallback = std::function<void(const SyncProgress&)>;

// Plotter: where a download waits in flash until it has been checked. Removed afterwards and at start-up.
constexpr const char* DL_BUNDLE  = "/bundle.part";
constexpr const char* DL_WEATHER = "/weather.part";
constexpr const char* DL_LIMITS  = "/limits.part";

class DataSyncManager {
public:
  DataSyncManager() = default;

  /** Initializes FAT32 SD reader (GPIO 5) and loads cached /marine_data.json on boot. */
  bool begin(MarineBundle& outBundle);

  bool isSdReady() const { return _sdReady; }

  /** Reads /marine_data.json from FAT32 microSD under SpiBusGuard(SPI_DEV_SD). */
  bool loadFromSD(MarineBundle& outBundle);

  /** Persists & restores last Wi-Fi synced weather + 97 cells in ESP32 NVS flash (no SD card required). */
  bool saveToNvsCache(const MarineBundle& bundle, const RuntimePhase4Cell* cells = nullptr, uint8_t cellCount = 0);
  bool loadFromNvsCache(MarineBundle& outBundle);

  /** Parses & validates MatsyaAI marine_bundle JSON (schema 1.0 or 2.0) into staged structs. */
  bool parseBundleJson(
      const char* jsonBuf,
      size_t len,
      MarineBundle& outBundle,
      RuntimePhase4Cell* outCells = nullptr,
      uint8_t* outCellCount = nullptr,
      RuntimePfzPoint* outPfz = nullptr,
      uint8_t* outPfzCount = nullptr);

  /** Blocking Harbour Wi-Fi Sync (retained for classic Garmin mode or direct calls). */
  bool syncOverWifi(MarineBundle& bundle, const SyncProgressCallback& onProgress = nullptr, const MarineSettings* cfg = nullptr);

  /** Non-blocking FreeRTOS background Harbour Wi-Fi Sync (zero UI/sensor stall). */
  bool startAsyncSync(const MarineSettings& cfg);
  /** Plotter: the networks to try, best signal first. Copied; not while a sync runs. */
  void setNetworks(const mui::WifiList& l) { if (!_syncRunning) _nets = l; }
  bool isSyncRunning() const { return _syncRunning; }

  /**
   * Polls background FreeRTOS worker from main loop.
   * Returns true on the single frame a completed result was swapped in (outOk indicates success).
   */
  bool pollAsyncSync(MarineBundle& outBundle, SyncProgress& outProgress, bool& outOk);

  /**
   * Plotter: the hourly weather file fetched in the same Wi-Fi session, or nullptr.
   * The caller owns it and must free() it. Kept even when the rest of the sync failed.
   */
  uint8_t* takeWeather(size_t& outLen);
  /** The same for the maritime boundaries. Not checked yet: mui::Limits does that. */
  uint8_t* takeLimits(size_t& outLen) { uint8_t* p = _stagedLim; _stagedLim = nullptr; outLen = p ? _stagedLimLen : 0; return p; }
  /** True once after a sync put new fishing predictions into gMarineStore. */
  bool takeSpotsArrived() { const bool a = _spotsArrived; _spotsArrived = false; return a; }
  /** UTC time from the server's Date header at the last sync, moved on to now. 0 when unknown. */
  uint32_t serverEpoch() const { return _serverEpoch ? _serverEpoch + (millis() - _serverEpochMs) / 1000UL : 0; }

  /** Diagnostic telemetry for Sync & Diagnostics screens */
  uint32_t    lastSuccessMs() const { return _lastSuccessMs; }
  uint32_t    lastAttemptMs() const { return _lastAttemptMs; }
  uint16_t    consecutiveFailures() const { return _consecutiveFailures; }
  uint32_t    syncSuccessCount() const { return _syncSuccessCount; }
  const char* lastError() const { return _lastError; }

  /** Seeds a safe built-in Maharashtra coastal fallback if SD card has no bundle yet. */
  static void loadBuiltInFallback(MarineBundle& outBundle);

private:
  bool               _sdReady            = false;
  volatile bool      _syncRunning        = false;
  volatile bool      _syncResultReady    = false;
  volatile bool      _syncOk             = false;
  volatile bool      _bundleReceived     = false;
  bool               _spotsArrived       = false;
  uint32_t           _lastSuccessMs      = 0;
  uint32_t           _lastAttemptMs      = 0;
  uint16_t           _consecutiveFailures = 0;
  uint32_t           _syncSuccessCount   = 0;
  char               _lastError[48]      = "NONE";

  SemaphoreHandle_t  _syncMtx            = nullptr;
  TaskHandle_t       _syncTask           = nullptr;
  SyncProgress       _asyncProgress;
  MarineSettings     _asyncCfg;

  MarineBundle*      _stagedBundle       = nullptr;
  RuntimePhase4Cell* _stagedCells        = nullptr;
  uint8_t            _stagedCellCount    = 0;
  RuntimePfzPoint*   _stagedPfz          = nullptr;
  uint8_t            _stagedPfzCount     = 0;

  uint8_t* volatile  _stagedWx           = nullptr;
  uint8_t* volatile  _stagedLim          = nullptr;
  volatile size_t    _stagedLimLen       = 0;
  volatile uint32_t  _serverEpoch        = 0;
  volatile uint32_t  _serverEpochMs      = 0;

  // The plotter's sync. While Wi-Fi is on, files only go to flash; they are read and checked after the
  // radio is off, so the JSON never needs memory at the same time as Wi-Fi and TLS.
  bool syncFail(const char* err, const char* stage, const char* detail);
  mui::WifiList _nets;
  bool joinKnown();
  bool downloadAll(const MarineSettings& cfg);
  int  downloadTo(const String& url, WiFiClient* secure, const char* path, size_t maxBytes, uint16_t waitMs = 30000, bool json = false);
  bool readWeather();
  void readLimits();
  bool runFlashSync(const MarineSettings& cfg, MarineBundle*& bundle, RuntimePhase4Cell*& cells, uint8_t& cellCount, RuntimePfzPoint*& pfz, uint8_t& pfzCount);
  bool ensureSdMounted();
  bool saveAtomicToSD(const uint8_t* data, size_t len);
  void setProgressSafe(bool active, bool ok, uint8_t pct, const char* stage, const char* detail);
  void emitProgress(const SyncProgressCallback& cb, bool active, bool ok, uint8_t pct, const char* stage, const char* detail);
  bool runSyncPipeline(
      const MarineSettings& cfg,
      MarineBundle& outBundle,
      RuntimePhase4Cell* outCells,
      uint8_t* outCellCount,
      RuntimePfzPoint* outPfz,
      uint8_t* outPfzCount,
      const SyncProgressCallback& cb);

  static void asyncSyncWorker(void* pvArg);
};

#endif
