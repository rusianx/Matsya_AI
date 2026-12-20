#include "data_sync.h"

#ifdef ARDUINO

#include "nav_engine.h"
#include "spot_bundle.h"

#if MATSYA_USE_PLOTTER
#include "plotter/units.h"
#include "root_ca.h"
#include <LittleFS.h>
#include "plotter/limits.h"
#include "plotter/weather.h"
#endif

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

namespace {

// RAII guarantee that Wi-Fi & Bluetooth radios ALWAYS shut down to protect battery at sea
struct WifiRadioOffGuard {
  ~WifiRadioOffGuard() {
    WiFi.disconnect(true, true);
    WiFi.mode(WIFI_OFF);
#if !defined(MATSYA_USE_PLOTTER)
    btStop();
#endif
  }
};

void copyStr(char* dst, size_t dstSize, const char* src) {
  if (dst == nullptr || dstSize == 0) {
    return;
  }
  if (src == nullptr) {
    dst[0] = '\0';
    return;
  }
  std::strncpy(dst, src, dstSize - 1);
  dst[dstSize - 1] = '\0';
}

bool validMahaCoord(double lat, double lon) {
  return (lat >= 14.5 && lat <= 21.5 && lon >= 70.0 && lon <= 75.5);
}

static constexpr uint32_t kNvsWxMagic = 0x4D575833UL; // "MWX3"

struct NvsWeatherCacheBlob {
  uint32_t          magic;
  uint32_t          crc32;
  char              generatedAt[28];
  char              source[48];
  char              schemaVersion[12];
  uint32_t          bundleBytes;
  SeaConditions     conditions;
  uint8_t           spotCount;
  Spot              spots[6];
  uint8_t           cellCount;
  RuntimePhase4Cell cells[MAX_RUNTIME_CELLS];
};

uint32_t computeBlobCrc32(const uint8_t* data, size_t len) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (uint8_t b = 0; b < 8; ++b) {
      crc = (crc >> 1) ^ (0xEDB88320UL & (-(crc & 1UL)));
    }
  }
  return ~crc;
}

}  // namespace

bool DataSyncManager::ensureSdMounted() {
#ifdef MATSYA_NO_SD
  // This build has no SD card fitted: never touch the SPI bus for it.
  return false;
#endif
  SpiBusGuard guard(SPI_DEV_SD);
  if (!guard.acquired()) {
    return false;
  }
  if (_sdReady) {
    return true;
  }
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_SD_CS);
  _sdReady = SD.begin(PIN_SD_CS, SPI, SD_SPI_FREQ_HZ);
  return _sdReady;
}

bool DataSyncManager::begin(MarineBundle& outBundle) {
  if (_syncMtx == nullptr) {
    _syncMtx = xSemaphoreCreateMutex();
  }

  const bool mounted = ensureSdMounted();
#ifdef MATSYA_NO_SD
  Serial.println("[DataSync] SD Card: not fitted in this build (flash-only mode)");
#else
  Serial.printf("[DataSync] SD Card (CS=%u @ %lu Hz): %s\n",
                PIN_SD_CS,
                static_cast<unsigned long>(SD_SPI_FREQ_HZ),
                mounted ? "MOUNTED" : "MISSING");
#endif

  if (mounted && loadFromSD(outBundle)) {
    outBundle.fromSd = true;
    Serial.printf("[DataSync] Loaded cached bundle %s (%u cells, %u spots, %lu B)\n",
                  SD_BUNDLE_PATH,
                  static_cast<unsigned>(gMarineStore.cellCount),
                  static_cast<unsigned>(outBundle.spotCount),
                  static_cast<unsigned long>(outBundle.bundleBytes));
    return true;
  }

#if MATSYA_USE_PLOTTER
  return false;  // the plotter keeps the whole package in LittleFS ("marine"), NVS only holds settings
#endif
  if (loadFromNvsCache(outBundle)) {
    Serial.printf("[DataSync] Restored NVS flash weather+grid cache (%u cells, gen=%s)\n",
                  static_cast<unsigned>(gMarineStore.cellCount),
                  outBundle.generatedAt);
    return true;
  }

  loadBuiltInFallback(outBundle);
  Serial.printf("[DataSync] Using verified baseline snapshot (%u cells, %u spots)\n",
                static_cast<unsigned>(gMarineStore.cellCount),
                static_cast<unsigned>(outBundle.spotCount));
  return false;
}

bool DataSyncManager::loadFromSD(MarineBundle& outBundle) {
  if (!ensureSdMounted()) {
    return false;
  }

  String payload;
  {
    SpiBusGuard guard(SPI_DEV_SD);
    if (!guard.acquired()) {
      return false;
    }
    if (!SD.exists(SD_BUNDLE_PATH)) {
      return false;
    }
    File file = SD.open(SD_BUNDLE_PATH, FILE_READ);
    if (!file) {
      return false;
    }
    const size_t fsize = file.size();
    if (fsize == 0 || fsize > 65536) {
      file.close();
      return false;
    }
    payload.reserve(fsize + 1);
    payload = file.readString();
    file.close();
  }

  if (payload.isEmpty()) {
    return false;
  }

  RuntimePhase4Cell* tmpCells = new (std::nothrow) RuntimePhase4Cell[MAX_RUNTIME_CELLS];
  RuntimePfzPoint*   tmpPfz   = new (std::nothrow) RuntimePfzPoint[MAX_RUNTIME_PFZ];
  uint8_t cellCnt = 0;
  uint8_t pfzCnt  = 0;

  const bool ok = parseBundleJson(payload.c_str(), payload.length(), outBundle, tmpCells, &cellCnt, tmpPfz, &pfzCnt);
  if (ok) {
    outBundle.fromSd = true;
    if (tmpCells && cellCnt > 0) {
      std::memcpy(gMarineStore.cells, tmpCells, static_cast<size_t>(cellCnt) * sizeof(RuntimePhase4Cell));
      gMarineStore.cellCount = cellCnt;
    }
    if (tmpPfz && pfzCnt > 0) {
      std::memcpy(gMarineStore.pfzPoints, tmpPfz, static_cast<size_t>(pfzCnt) * sizeof(RuntimePfzPoint));
      gMarineStore.pfzCount = pfzCnt;
    }
  }
  delete[] tmpCells;
  delete[] tmpPfz;
  return ok;
}

namespace {
bool parseBundleDoc(const JsonDocument& doc, size_t len, MarineBundle& outBundle, RuntimePhase4Cell* outCells, uint8_t* outCellCount,
                    RuntimePfzPoint* outPfz, uint8_t* outPfzCount) {
  const char* schemaVer = doc["schema_version"] | "1.0";
  if (std::strcmp(schemaVer, "1.0") != 0 && std::strcmp(schemaVer, "2.0") != 0) {
    Serial.printf("[DataSync] Unsupported schema_version: %s\n", schemaVer);
    return false;
  }

  std::unique_ptr<MarineBundle> keep(new (std::nothrow) MarineBundle());  // too big for the stack of the sync task
  if (!keep) return false;
  MarineBundle& parsed = *keep;
  parsed.loaded      = true;
  parsed.bundleBytes = static_cast<uint32_t>(len);
  copyStr(parsed.schemaVersion, sizeof(parsed.schemaVersion), schemaVer);
  copyStr(parsed.generatedAt, sizeof(parsed.generatedAt), doc["generated_at"] | "CACHED");
  copyStr(parsed.region, sizeof(parsed.region), doc["region"] | "Maharashtra Coast");
  copyStr(parsed.source, sizeof(parsed.source), doc["source"] | "MatsyaAI");

  JsonObjectConst cond = doc["conditions"].as<JsonObjectConst>();
  if (!cond.isNull()) {
    parsed.conditions.hasLiveWave    = cond["has_live_wave"] | false;
    parsed.conditions.hasLiveWind    = cond["has_live_wind"] | false;
    parsed.conditions.hasLiveSst     = cond["has_live_sst"] | false;
    parsed.conditions.hasLiveCurrent = cond["has_live_current"] | false;
    parsed.conditions.isStale        = cond["is_stale"] | !(parsed.conditions.hasLiveWave || parsed.conditions.hasLiveWind);

    parsed.conditions.sstC           = cond["sst_c"] | 0.0f;
    parsed.conditions.thermalFront   = cond["thermal_front"] | false;
    parsed.conditions.current.speedKnots = cond["current_knots"] | 0.0f;
    parsed.conditions.current.dirDeg     = cond["current_dir_deg"] | 0.0f;
    copyStr(parsed.conditions.current.cardinal,
            sizeof(parsed.conditions.current.cardinal),
            cond["current_dir_cardinal"] | "--");
    parsed.conditions.waveHeightM    = cond["wave_height_m"] | 0.0f;
    parsed.conditions.wavePeriodS    = cond["wave_period_s"] | 0.0f;
    parsed.conditions.windSpeedKnots = cond["wind_knots"] | 0.0f;
    copyStr(parsed.conditions.windDir, sizeof(parsed.conditions.windDir), cond["wind_dir_cardinal"] | "--");
    copyStr(parsed.conditions.tideState, sizeof(parsed.conditions.tideState), cond["tide_state"] | "UNAVAILABLE");
    copyStr(parsed.conditions.optimalWindow, sizeof(parsed.conditions.optimalWindow), cond["optimal_window"] | "UNAVAILABLE");
    copyStr(parsed.conditions.safetyStatus, sizeof(parsed.conditions.safetyStatus), cond["safety_status"] | "NO_WARN_DATA");
    copyStr(parsed.conditions.forecastTime, sizeof(parsed.conditions.forecastTime), cond["forecast_time"] | "UNAVAILABLE");
    copyStr(parsed.conditions.validUntil, sizeof(parsed.conditions.validUntil), cond["valid_until"] | "UNAVAILABLE");
    copyStr(parsed.conditions.sunriseIst, sizeof(parsed.conditions.sunriseIst), cond["sunrise_ist"] | "UNAVAILABLE");
    copyStr(parsed.conditions.sunsetIst, sizeof(parsed.conditions.sunsetIst), cond["sunset_ist"] | "UNAVAILABLE");
    copyStr(parsed.conditions.advisorySource, sizeof(parsed.conditions.advisorySource), cond["advisory_source"] | "NONE");

    static const char* const kDefDist[5] = { "Palghar", "Mumbai", "Raigad", "Ratnagiri", "Sindhudurg" };
    for (int i = 0; i < 5; ++i) {
      copyStr(parsed.conditions.districts[i].name, sizeof(parsed.conditions.districts[i].name), kDefDist[i]);
      parsed.conditions.districts[i].waveM   = 0.0f;
      parsed.conditions.districts[i].windKmh = 0.0f;
      parsed.conditions.districts[i].valid   = false;
    }
    JsonArrayConst distArr = cond["districts"].as<JsonArrayConst>();
    if (!distArr.isNull()) {
      int di = 0;
      for (JsonObjectConst dObj : distArr) {
        if (di >= 5) break;
        copyStr(parsed.conditions.districts[di].name, sizeof(parsed.conditions.districts[di].name), dObj["name"] | kDefDist[di]);
        parsed.conditions.districts[di].waveM   = dObj["wave_m"] | 0.0f;
        parsed.conditions.districts[di].windKmh = dObj["wind_kmh"] | 0.0f;
        parsed.conditions.districts[di].valid   = dObj["valid"] | false;
        ++di;
      }
    }
  }

  // Phase 4 cells and INCOIS zones
  uint8_t validCells = 0;
  if (outCells != nullptr && outCellCount != nullptr) *outCellCount = validCells = spotbundle::parseCells(doc, outCells);
  if (outPfz != nullptr && outPfzCount != nullptr) *outPfzCount = spotbundle::parseZones(doc, outPfz);
  parsed.spotMeta = spotbundle::parseMeta(doc);
  parsed.namedCount = spotbundle::parseNamed(doc, parsed.named);

  // Parse backward-compatible spots array
  size_t validSpots = 0;
  JsonArrayConst spotsArr = doc["spots"].as<JsonArrayConst>();
  if (!spotsArr.isNull()) {
    for (JsonObjectConst item : spotsArr) {
      if (validSpots >= MAX_SPOTS) break;
      const double lat = item["lat"] | 0.0;
      const double lon = item["lon"] | 0.0;
      if (!validMahaCoord(lat, lon)) continue;

      Spot& s = parsed.spots[validSpots];
      copyStr(s.id, sizeof(s.id), item["id"] | "Z00");
      copyStr(s.name, sizeof(s.name), item["name"] | "Zone");
      copyStr(s.species, sizeof(s.species), item["species"] | "ACTIVITY");
      s.latitude      = lat;
      s.longitude     = lon;
      s.confidencePct = static_cast<uint8_t>(constrain(static_cast<int>(item["confidence_pct"] | 0), 0, 100));
      s.sstC          = item["sst_c"] | parsed.conditions.sstC;
      s.thermalFront  = item["thermal_front"] | false;
      s.depthM        = item["depth_m"] | 0.0f;
      s.current.speedKnots = item["current_knots"] | parsed.conditions.current.speedKnots;
      s.current.dirDeg     = item["current_dir_deg"] | parsed.conditions.current.dirDeg;
      copyStr(s.current.cardinal,
              sizeof(s.current.cardinal),
              item["current_dir_cardinal"] | parsed.conditions.current.cardinal);
      ++validSpots;
    }
  } else if (validCells > 0 && outCells != nullptr) {
    const uint8_t n = (validCells < 6) ? validCells : 6;
    for (uint8_t i = 0; i < n; ++i) {
      Spot& s = parsed.spots[i];
      std::snprintf(s.id, sizeof(s.id), "C%02u", static_cast<unsigned>(i + 1));
      std::snprintf(s.name, sizeof(s.name), "Cell #%u", static_cast<unsigned>(i + 1));
      copyStr(s.species, sizeof(s.species), "ACTIVITY");
      s.latitude      = outCells[i].lat;
      s.longitude     = outCells[i].lon;
      s.confidencePct = static_cast<uint8_t>(min<int>(100, (outCells[i].probTenths + 5) / 10));
      s.current       = parsed.conditions.current;
      ++validSpots;
    }
  }

  if (validCells == 0 && validSpots == 0) {
    Serial.println("[DataSync] Rejected bundle: no valid coordinates inside Maharashtra bounds");
    return false;
  }

  parsed.spotCount = validSpots;
  outBundle        = parsed;
  return true;
}
}  // namespace

bool DataSyncManager::parseBundleJson(
    const char* jsonBuf,
    size_t len,
    MarineBundle& outBundle,
    RuntimePhase4Cell* outCells,
    uint8_t* outCellCount,
    RuntimePfzPoint* outPfz,
    uint8_t* outPfzCount) {
  if (jsonBuf == nullptr || len == 0 || len > 65536) {
    return false;
  }

  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, jsonBuf, len);
  if (err) {
    Serial.printf("[DataSync] JSON parse error: %s\n", err.c_str());
    return false;
  }
  return parseBundleDoc(doc, len, outBundle, outCells, outCellCount, outPfz, outPfzCount);
}

bool DataSyncManager::saveAtomicToSD(const uint8_t* data, size_t len) {
  if (data == nullptr || len == 0 || !ensureSdMounted()) {
    return false;
  }

  SpiBusGuard guard(SPI_DEV_SD);
  if (!guard.acquired()) {
    return false;
  }

  if (SD.exists(SD_BUNDLE_TMP_PATH)) {
    SD.remove(SD_BUNDLE_TMP_PATH);
  }

  File tmp = SD.open(SD_BUNDLE_TMP_PATH, FILE_WRITE);
  if (!tmp) {
    Serial.println("[DataSync] Failed to open /marine_data.tmp");
    return false;
  }

  const size_t written = tmp.write(data, len);
  tmp.flush();
  tmp.close();

  if (written != len) {
    SD.remove(SD_BUNDLE_TMP_PATH);
    return false;
  }

  // Re-open temporary file to verify written length and valid JSON leading brace before replacing old cache
  File verify = SD.open(SD_BUNDLE_TMP_PATH, FILE_READ);
  if (!verify) {
    SD.remove(SD_BUNDLE_TMP_PATH);
    return false;
  }
  const size_t verifiedSize = verify.size();
  int firstChar = -1;
  while (verify.available() > 0) {
    int c = verify.read();
    if (!std::isspace(c)) {
      firstChar = c;
      break;
    }
  }
  verify.close();

  if (verifiedSize != len || firstChar != '{') {
    Serial.printf("[DataSync] SD verification failed (size=%u/%u, first=%d)\n",
                  static_cast<unsigned>(verifiedSize),
                  static_cast<unsigned>(len),
                  firstChar);
    SD.remove(SD_BUNDLE_TMP_PATH);
    return false;
  }

  if (SD.exists(SD_BUNDLE_PATH)) {
    SD.remove(SD_BUNDLE_PATH);
  }
  if (!SD.rename(SD_BUNDLE_TMP_PATH, SD_BUNDLE_PATH)) {
    Serial.println("[DataSync] SD.rename(/marine_data.tmp -> /marine_data.json) failed");
    return false;
  }
  return true;
}

void DataSyncManager::setProgressSafe(bool active, bool ok, uint8_t pct, const char* stage, const char* detail) {
  if (_syncMtx && xSemaphoreTake(_syncMtx, pdMS_TO_TICKS(100)) == pdTRUE) {
    _asyncProgress.active  = active;
    _asyncProgress.success = ok;
    _asyncProgress.pct     = pct;
    copyStr(_asyncProgress.stage, sizeof(_asyncProgress.stage), stage);
    copyStr(_asyncProgress.detail, sizeof(_asyncProgress.detail), detail);
    xSemaphoreGive(_syncMtx);
  }
}

void DataSyncManager::emitProgress(
    const SyncProgressCallback& cb,
    bool active,
    bool ok,
    uint8_t pct,
    const char* stage,
    const char* detail) {
  setProgressSafe(active, ok, pct, stage, detail);
  if (!cb) return;
  SyncProgress sp;
  sp.active  = active;
  sp.success = ok;
  sp.pct     = pct;
  copyStr(sp.stage, sizeof(sp.stage), stage);
  copyStr(sp.detail, sizeof(sp.detail), detail);
  cb(sp);
}

uint8_t* DataSyncManager::takeWeather(size_t& outLen) {
  uint8_t* p = _stagedWx;
  _stagedWx = nullptr;
#if MATSYA_USE_PLOTTER
  outLen = p ? sizeof(mui::WxPack) : 0;
#else
  outLen = 0;
#endif
  return p;
}

#if MATSYA_USE_PLOTTER
namespace {
// Counts and checksums what goes through it into a file.
class CheckedFile : public Stream {
 public:
  CheckedFile(File& f, size_t maxBytes) : _f(f), _limit(maxBytes) {}
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t* p, size_t n) override {
    if (bytes + n > _limit || _f.write(p, n) != n) return 0;  // too big, or flash is full: stops the download
    crc = crcAdd(crc, p, n);
    bytes += n;
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  static uint32_t crcAdd(uint32_t c, const uint8_t* p, size_t n) {
    for (; n; n--) { c ^= *p++; for (int b = 0; b < 8; b++) c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1UL))); }
    return c;
  }
  uint32_t crc = 0xFFFFFFFFUL;
  size_t bytes = 0;
 private:
  File& _f;
  size_t _limit;
};
constexpr size_t MAX_BUNDLE_BYTES = 128 * 1024;
enum { DL_OK = 0, DL_NET = -1, DL_FLASH = -2, DL_DAMAGED = -3, DL_NOT_DATA = -4 };  // above 0: HTTP status
}  // namespace

bool DataSyncManager::syncFail(const char* err, const char* stage, const char* detail) {
  copyStr(_lastError, sizeof(_lastError), err);
  ++_consecutiveFailures;
  setProgressSafe(false, false, 0, stage, detail);
  Serial.printf("[DataSync] %s: %s\n", stage, err);
  return false;
}

// One GET into a file. The file counts only when it is complete, reads back the same from flash and,
// if the server sent X-Content-CRC32, matches that too.
int DataSyncManager::downloadTo(const String& url, WiFiClient* secure, const char* path, size_t maxBytes, uint16_t waitMs, bool json) {
  HTTPClient http;
  http.setConnectTimeout(10000);
  http.setTimeout(waitMs);
  const char* keep[] = {"Date", "X-Content-CRC32", "Content-Type"};
  http.collectHeaders(keep, 3);
  if (!(secure ? http.begin(*secure, url) : http.begin(url))) return DL_NET;
  const int code = http.GET();

  // "Sat, 19 Dec 2026 12:34:56 GMT": the clock until GPS has the time
  char mon[4] = "";
  int d, y, h, mi, s;
  if (sscanf(http.header("Date").c_str(), "%*3s, %d %3s %d %d:%d:%d", &d, mon, &y, &h, &mi, &s) == 6) {
    const char* names = "JanFebMarAprMayJunJulAugSepOctNovDec";
    const char* at = strstr(names, mon);
    if (at && y >= 2026) {
      _serverEpoch   = mui::epochOf(y, static_cast<int>(at - names) / 3 + 1, d, h, mi, s);
      _serverEpochMs = millis();
    }
  }
  if (code != HTTP_CODE_OK) { http.end(); return code > 0 ? code : DL_NET; }
  // a host that is still starting, or the login page of a public Wi-Fi
  if (json && !http.header("Content-Type").startsWith("application/json")) { http.end(); return DL_NOT_DATA; }
  const int want = http.getSize();  // -1 when the server does not say
  if (want > 0 && (static_cast<size_t>(want) > maxBytes || LittleFS.usedBytes() + want + 16384 > LittleFS.totalBytes())) { http.end(); return DL_FLASH; }

  File f = LittleFS.open(path, "w");
  if (!f) { http.end(); return DL_FLASH; }
  CheckedFile out(f, maxBytes);
  const int got = http.writeToStream(&out);
  const String sent = http.header("X-Content-CRC32");
  http.end();
  f.close();
  int result = got == HTTPC_ERROR_STREAM_WRITE ? DL_FLASH : got < 0 || out.bytes == 0 || (want > 0 && out.bytes != static_cast<size_t>(want)) ? DL_NET : DL_OK;
  if (result == DL_OK) {
    uint32_t crc = 0xFFFFFFFFUL;
    uint8_t b[256];
    size_t n, total = 0;
    File r = LittleFS.open(path, "r");
    while (r && (n = r.read(b, sizeof(b))) > 0) { crc = CheckedFile::crcAdd(crc, b, n); total += n; }
    r.close();
    if (total != out.bytes || crc != out.crc) result = DL_FLASH;
    else if (sent.length() && strtoul(sent.c_str(), nullptr, 16) != static_cast<uint32_t>(~crc)) result = DL_DAMAGED;
  }
  if (result != DL_OK) LittleFS.remove(path);
  return result;
}

// Joins the strongest network the device knows. Networks that are not heard are tried too: they may hide.
bool DataSyncManager::joinKnown() {
  int rssi[mui::WIFI_MAX] = {};
  if (_nets.n > 1) {
    const int heard = WiFi.scanNetworks();
    for (int i = 0; i < heard; i++) {
      const int k = _nets.find(WiFi.SSID(i).c_str());
      if (k >= 0 && (!rssi[k] || WiFi.RSSI(i) > rssi[k])) rssi[k] = WiFi.RSSI(i);
    }
    WiFi.scanDelete();
  }
  uint8_t order[mui::WIFI_MAX];
  const int n = _nets.order(rssi, order);
  for (int i = 0; i < n; i++) {
    const mui::WifiNet& w = _nets.net[order[i]];
    WiFi.disconnect();
    WiFi.begin(w.ssid, w.pass[0] ? w.pass : nullptr);
    const uint32_t t0 = millis(), wait = n == 1 ? 15000UL : 12000UL;
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < wait) {
      setProgressSafe(true, false, static_cast<uint8_t>(12 + (i * wait + millis() - t0) * 23UL / (n * wait)), "CONNECTING", w.ssid);
      delay(250);
    }
    if (WiFi.status() == WL_CONNECTED) return true;
  }
  return false;
}

bool DataSyncManager::downloadAll(const MarineSettings& cfg) {
  if (cfg.wifiSsid[0] == '\0' && !_nets.n) return syncFail("WIFI SSID NOT SET", "NO WIFI CONFIG", "Set SSID in secrets.h");
  if (LittleFS.totalBytes() == 0 || LittleFS.usedBytes() + 65536 > LittleFS.totalBytes()) return syncFail("FLASH STORAGE FULL", "STORAGE FULL", "Kept the old data");

  WifiRadioOffGuard radioGuard;  // off again whatever happens
  setProgressSafe(true, false, 10, "WIFI ON", cfg.wifiSsid);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  if (!_nets.n) _nets.add(cfg.wifiSsid, cfg.wifiPass);
  if (!joinKnown()) return syncFail("WIFI TIMEOUT", "WIFI TIMEOUT", "Check hotspot");

  const bool tls = std::strncmp(cfg.syncUrl, "https://", 8) == 0;
  std::unique_ptr<WiFiClientSecure> sec(tls ? new (std::nothrow) WiFiClientSecure() : nullptr);
  if (tls && !sec) return syncFail("LOW MEMORY", "LOW MEMORY", "");
  if (tls) sec->setCACert(kRootCerts);

  setProgressSafe(true, false, 40, "DOWNLOADING DATA", "");
  int got = downloadTo(cfg.syncUrl, sec.get(), DL_BUNDLE, MAX_BUNDLE_BYTES, tls ? 60000 : 30000, true);
  // A free host stops when nobody uses it and needs up to a minute to start again.
  for (int again = 0; tls && again < 4 && (got == DL_NET || got == DL_NOT_DATA || got == 502 || got == 503 || got == 504); again++) {
    setProgressSafe(true, false, static_cast<uint8_t>(42 + again * 5), "WAKING SERVER", "");
    delay(8000);
    got = downloadTo(cfg.syncUrl, sec.get(), DL_BUNDLE, MAX_BUNDLE_BYTES, 60000, true);
  }
  Serial.printf("[DataSync] bundle %d, heap %u, largest %u\n", got, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  if (got != DL_OK) {
    char msg[32];
    std::snprintf(msg, sizeof(msg), got > 0 ? "HTTP STATUS %d" : got == DL_FLASH ? "FLASH WRITE FAILED" : got == DL_DAMAGED ? "DAMAGED DOWNLOAD" : got == DL_NOT_DATA ? "NOT MATSYA DATA" : "NO ANSWER FROM SERVER", got);
    return syncFail(msg, "SERVER ERROR", msg);
  }

  // the weather file is in the same folder of the server
  setProgressSafe(true, false, 65, "DOWNLOADING WEATHER", "");
  String url(cfg.syncUrl);
  const int q = url.indexOf('?');
  if (q >= 0) url.remove(q);
  const String dir = url.substring(0, url.lastIndexOf('/') + 1);
  const int wx = downloadTo(dir + "marine_weather.bin", sec.get(), DL_WEATHER, sizeof(mui::WxPack));
  setProgressSafe(true, false, 78, "DOWNLOADING BOUNDARIES", "");
  const int lim = downloadTo(dir + "offline-assets/maritime-limits.bin", sec.get(), DL_LIMITS, mui::LIMITS_MAX_BYTES);  // may be missing: the old ones stay
  Serial.printf("[DataSync] weather %d, boundaries %d\n", wx, lim);
  return true;  // without it the fishing data still counts; readWeather() reports it
}

// Size, layout and CRC are checked before use.
bool DataSyncManager::readWeather() {
  const size_t want = sizeof(mui::WxPack);
  File f = LittleFS.open(DL_WEATHER, "r");
  if (!f || f.size() != want) return false;
  uint8_t* buf = static_cast<uint8_t*>(malloc(want));
  if (!buf) return false;
  uint32_t crc = 0;
  bool ok = f.read(buf, want) == want;
  memcpy(&crc, buf + want - 4, 4);
  ok = ok && memcmp(buf, "MWX4", 4) == 0 && mui::crc32(buf, want - 4) == crc;
  if (!ok) { free(buf); return false; }
  uint8_t* old = _stagedWx;
  _stagedWx = buf;
  free(old);
  return true;
}

void DataSyncManager::readLimits() {
  File f = LittleFS.open(DL_LIMITS, "r");
  const size_t n = f ? f.size() : 0;
  if (!n || n > mui::LIMITS_MAX_BYTES || _stagedLim) return;
  uint8_t* buf = static_cast<uint8_t*>(malloc(n));
  if (buf && f.read(buf, n) == n) { _stagedLimLen = n; _stagedLim = buf; } else free(buf);
}

bool DataSyncManager::runFlashSync(const MarineSettings& cfg, MarineBundle*& bundle, RuntimePhase4Cell*& cells, uint8_t& cellCount, RuntimePfzPoint*& pfz, uint8_t& pfzCount) {
  struct Cleanup { ~Cleanup() { for (const char* p : { DL_BUNDLE, DL_WEATHER, DL_LIMITS }) if (LittleFS.exists(p)) LittleFS.remove(p); } } cleanup;
  _lastAttemptMs = millis();
  _bundleReceived = false;
  if (!downloadAll(cfg)) return false;

  setProgressSafe(true, false, 85, "CHECKING DATA", "");
  {
    bundle = new (std::nothrow) MarineBundle();
    cells  = new (std::nothrow) RuntimePhase4Cell[MAX_RUNTIME_CELLS];
    pfz    = new (std::nothrow) RuntimePfzPoint[MAX_RUNTIME_PFZ];
    if (!bundle || !cells || !pfz) return syncFail("LOW MEMORY", "LOW MEMORY", "Kept the old data");
    File f = LittleFS.open(DL_BUNDLE, "r");
    const size_t len = f ? f.size() : 0;
    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err == DeserializationError::NoMemory) return syncFail("LOW MEMORY", "LOW MEMORY", "Kept the old data");
    if (err || !parseBundleDoc(doc, len, *bundle, cells, &cellCount, pfz, &pfzCount) || cellCount == 0)
      return syncFail("BAD DATA FROM SERVER", "BAD DATA", "Kept the old data");
  }
  bundle->fromWifi = true;
  _bundleReceived = true;
  readLimits();
  if (!readWeather()) return syncFail("NO WEATHER FILE", "NO WEATHER", "Server sent no weather");  // the skipper must know

  _lastSuccessMs = millis();
  _consecutiveFailures = 0;
  ++_syncSuccessCount;
  copyStr(_lastError, sizeof(_lastError), "NONE");
  char done[40];
  std::snprintf(done, sizeof(done), "%u cells, %u zones", static_cast<unsigned>(cellCount), static_cast<unsigned>(pfzCount));
  setProgressSafe(false, true, 100, "SYNC COMPLETE", done);
  return true;
}
#endif

bool DataSyncManager::runSyncPipeline(
    const MarineSettings& cfg,
    MarineBundle& outBundle,
    RuntimePhase4Cell* outCells,
    uint8_t* outCellCount,
    RuntimePfzPoint* outPfz,
    uint8_t* outPfzCount,
    const SyncProgressCallback& cb) {
  _lastAttemptMs = millis();
  _bundleReceived = false;

  if (cfg.wifiSsid[0] == '\0') {
    copyStr(_lastError, sizeof(_lastError), "WIFI SSID NOT SET");
    ++_consecutiveFailures;
    emitProgress(cb, false, false, 0, "NO WIFI CONFIG", "Set SSID in NVS/secrets.h");
    return false;
  }

  WifiRadioOffGuard radioGuard; // Unconditionally shuts off Wi-Fi + BT on exit

  emitProgress(cb, true, false, 10, "WIFI INIT", cfg.wifiSsid);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(cfg.wifiSsid, cfg.wifiPass);

  const uint32_t tStart = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - tStart) < 15000UL) {
    const uint8_t pct = static_cast<uint8_t>(12 + ((millis() - tStart) * 28UL) / 15000UL);
    emitProgress(cb, true, false, pct, "CONNECTING WIFI", cfg.wifiSsid);
    delay(250);
  }

  if (WiFi.status() != WL_CONNECTED) {
    copyStr(_lastError, sizeof(_lastError), "WIFI TIMEOUT");
    ++_consecutiveFailures;
    emitProgress(cb, false, false, 0, "WIFI TIMEOUT", "Check hotspot SSID");
    return false;
  }

  emitProgress(cb, true, false, 48, "HTTP GET BUNDLE", WiFi.localIP().toString().c_str());

  HTTPClient http;
  http.setConnectTimeout(10000);
  http.setTimeout(15000);

  bool began = false;
  WiFiClientSecure secClient;
  if (std::strncmp(cfg.syncUrl, "https://", 8) == 0) {
    bool caLoaded = false;
#ifdef MATSYA_ROOT_CA
    secClient.setCACert(MATSYA_ROOT_CA);
    caLoaded = true;
#endif
    if (!caLoaded && ensureSdMounted()) {
      SpiBusGuard guard(SPI_DEV_SD);
      if (guard.acquired() && SD.exists("/certs/root_ca.pem")) {
        File caFile = SD.open("/certs/root_ca.pem", FILE_READ);
        if (caFile) {
          caLoaded = secClient.loadCACert(caFile, caFile.size());
          caFile.close();
        }
      }
    }
    if (!caLoaded) {
      copyStr(_lastError, sizeof(_lastError), "TLS CA CERT MISSING");
      ++_consecutiveFailures;
#ifdef MATSYA_NO_SD
      emitProgress(cb, false, false, 0, "TLS CERT MISSING", "Use an http:// sync URL");
#else
      emitProgress(cb, false, false, 0, "TLS CERT MISSING", "Put /certs/root_ca.pem on SD");
#endif
      return false;
    }
    began = http.begin(secClient, cfg.syncUrl);
  } else {
    began = http.begin(cfg.syncUrl);
  }

  if (!began) {
    copyStr(_lastError, sizeof(_lastError), "INVALID SYNC URL");
    ++_consecutiveFailures;
    emitProgress(cb, false, false, 0, "HTTP ERROR", "Invalid sync URL");
    return false;
  }

  const int statusCode = http.GET();
  if (statusCode != HTTP_CODE_OK) {
    char msg[40];
    std::snprintf(msg, sizeof(msg), "HTTP status %d", statusCode);
    copyStr(_lastError, sizeof(_lastError), msg);
    ++_consecutiveFailures;
    http.end();
    emitProgress(cb, false, false, 0, "SERVER ERROR", msg);
    return false;
  }

  emitProgress(cb, true, false, 68, "PARSING JSON", "Validating schema & bounds");
  String body = http.getString();
  http.end();

  if (!parseBundleJson(body.c_str(), body.length(), outBundle, outCells, outCellCount, outPfz, outPfzCount)) {
    copyStr(_lastError, sizeof(_lastError), "INVALID BUNDLE JSON");
    ++_consecutiveFailures;
    emitProgress(cb, false, false, 0, "INVALID JSON", "Kept prior cached bundle");
    return false;
  }

  outBundle.fromWifi      = true;
  outBundle.fromSd        = false;
  outBundle.fromNvs       = false;
  outBundle.syncedAtEpoch = millis() / 1000UL;

  emitProgress(cb, true, false, 82, "SAVING NVS FLASH", "Persisting weather & cells");
  if (saveToNvsCache(outBundle, outCells, outCellCount ? *outCellCount : 0)) {
    outBundle.fromNvs = true;
  }

#ifndef MATSYA_NO_SD
  emitProgress(cb, true, false, 90, "VERIFYING SD", SD_BUNDLE_PATH);
  if (saveAtomicToSD(reinterpret_cast<const uint8_t*>(body.c_str()), body.length())) {
    outBundle.fromSd = true;
  }
#endif

  _bundleReceived = true;

  _lastSuccessMs       = millis();
  _consecutiveFailures = 0;
  ++_syncSuccessCount;
  copyStr(_lastError, sizeof(_lastError), "NONE");

  char okDetail[40];
  std::snprintf(okDetail, sizeof(okDetail), "%u cells | WiFi OFF",
                static_cast<unsigned>(outCellCount && *outCellCount > 0 ? *outCellCount : outBundle.spotCount));
  emitProgress(cb, false, true, 100, "SYNC COMPLETE", okDetail);
  return true;
}

bool DataSyncManager::syncOverWifi(MarineBundle& bundle, const SyncProgressCallback& onProgress, const MarineSettings* cfg) {
  MarineSettings localCfg;
  if (cfg != nullptr) localCfg = *cfg;

  RuntimePhase4Cell* tmpCells = new (std::nothrow) RuntimePhase4Cell[MAX_RUNTIME_CELLS];
  RuntimePfzPoint*   tmpPfz   = new (std::nothrow) RuntimePfzPoint[MAX_RUNTIME_PFZ];
  MarineBundle*      cand     = new (std::nothrow) MarineBundle();
  uint8_t cellCnt = 0;
  uint8_t pfzCnt  = 0;
  bool ok = false;

  if (cand != nullptr) {
    ok = runSyncPipeline(localCfg, *cand, tmpCells, &cellCnt, tmpPfz, &pfzCnt, onProgress);
    if (ok) {
      bundle = *cand;
      if (tmpCells && cellCnt > 0) {
        std::memcpy(gMarineStore.cells, tmpCells, static_cast<size_t>(cellCnt) * sizeof(RuntimePhase4Cell));
        gMarineStore.cellCount = cellCnt;
      }
      if (tmpPfz && pfzCnt > 0) {
        std::memcpy(gMarineStore.pfzPoints, tmpPfz, static_cast<size_t>(pfzCnt) * sizeof(RuntimePfzPoint));
        gMarineStore.pfzCount = pfzCnt;
      }
    }
  }
  delete cand;
  delete[] tmpCells;
  delete[] tmpPfz;
  return ok;
}

void DataSyncManager::asyncSyncWorker(void* pvArg) {
  DataSyncManager* self = static_cast<DataSyncManager*>(pvArg);
  if (self != nullptr) {
    uint8_t cellCnt = 0;
    uint8_t pfzCnt  = 0;
    bool ok = false;
#if MATSYA_USE_PLOTTER
    MarineBundle*      cand  = nullptr;  // made after the download, when the radio has given its memory back
    RuntimePhase4Cell* cells = nullptr;
    RuntimePfzPoint*   pfz   = nullptr;
    ok = self->runFlashSync(self->_asyncCfg, cand, cells, cellCnt, pfz, pfzCnt);
#else
    MarineBundle*      cand  = new (std::nothrow) MarineBundle();
    RuntimePhase4Cell* cells = new (std::nothrow) RuntimePhase4Cell[MAX_RUNTIME_CELLS];
    RuntimePfzPoint*   pfz   = new (std::nothrow) RuntimePfzPoint[MAX_RUNTIME_PFZ];
    if (cand != nullptr) {
      ok = self->runSyncPipeline(self->_asyncCfg, *cand, cells, &cellCnt, pfz, &pfzCnt, nullptr);
    }
#endif

    if (self->_syncMtx && xSemaphoreTake(self->_syncMtx, pdMS_TO_TICKS(500)) == pdTRUE) {
      if (cand != nullptr && (ok || self->_bundleReceived)) {  // new predictions count even without new weather
        delete self->_stagedBundle;
        delete[] self->_stagedCells;
        delete[] self->_stagedPfz;
        self->_stagedBundle    = cand;
        self->_stagedCells     = cells;
        self->_stagedCellCount = cellCnt;
        self->_stagedPfz       = pfz;
        self->_stagedPfzCount  = pfzCnt;
      } else {
        delete cand;
        delete[] cells;
        delete[] pfz;
      }
      self->_syncOk          = ok;
      self->_syncResultReady = true;
      self->_syncRunning     = false;
      xSemaphoreGive(self->_syncMtx);
    } else {
      delete cand;
      delete[] cells;
      delete[] pfz;
      self->_syncOk          = false;
      self->_syncResultReady = true;
      self->_syncRunning     = false;
    }
    self->_syncTask = nullptr;
  }
  vTaskDelete(nullptr);
}

bool DataSyncManager::startAsyncSync(const MarineSettings& cfg) {
  if (_syncRunning) {
    return false;
  }
  if (_syncMtx == nullptr) {
    _syncMtx = xSemaphoreCreateMutex();
  }
  _asyncCfg        = cfg;
  _syncRunning     = true;
  _syncResultReady = false;
  _syncOk          = false;
  setProgressSafe(true, false, 5, "STARTING SYNC", cfg.wifiSsid[0] ? cfg.wifiSsid : "Check Wi-Fi SSID");

  const BaseType_t created = xTaskCreatePinnedToCore(
      DataSyncManager::asyncSyncWorker,
      "matsya_sync",
      8192,
      this,
      1,
      &_syncTask,
      0);
  if (created != pdPASS) {
    _syncRunning = false;
    copyStr(_lastError, sizeof(_lastError), "SYNC TASK OOM");
    setProgressSafe(false, false, 0, "TASK OOM", "Low heap");
    return false;
  }
  return true;
}

bool DataSyncManager::pollAsyncSync(MarineBundle& outBundle, SyncProgress& outProgress, bool& outOk) {
  bool completed = false;
  if (_syncMtx && xSemaphoreTake(_syncMtx, 0) == pdTRUE) {
    outProgress = _asyncProgress;
    if (_syncResultReady) {
      _syncResultReady = false;
      completed        = true;
      outOk            = _syncOk;
      if (_stagedBundle != nullptr) {
        outBundle = *_stagedBundle;
        const SpotMeta& m = _stagedBundle->spotMeta;
        if (_stagedCells != nullptr && _stagedCellCount > 0) {
          std::memcpy(gMarineStore.cells, _stagedCells, static_cast<size_t>(_stagedCellCount) * sizeof(RuntimePhase4Cell));
          gMarineStore.cellCount = _stagedCellCount;
          const SpotMeta was = gMarineStore.meta;
          gMarineStore.meta = m;
          gMarineStore.meta.synced      = true;
          gMarineStore.meta.syncedAt    = serverEpoch();
          if (_stagedPfzCount == 0) {  // no advisory in this package: the last one stays, with its own dates
            gMarineStore.meta.pfzIssued = was.pfzIssued;
            gMarineStore.meta.pfzUntil  = was.pfzUntil;
            gMarineStore.meta.zonesSent = gMarineStore.pfzCount;
          }
          gMarineStore.namedCount = _stagedBundle->namedCount;
          std::memcpy(gMarineStore.named, _stagedBundle->named, sizeof(gMarineStore.named));
#if MATSYA_USE_PLOTTER
          gMarineStore.conditions = _stagedBundle->conditions;
#endif
          _spotsArrived = true;
        }
        if (_stagedPfz != nullptr && _stagedPfzCount > 0) {
          std::memcpy(gMarineStore.pfzPoints, _stagedPfz, static_cast<size_t>(_stagedPfzCount) * sizeof(RuntimePfzPoint));
          gMarineStore.pfzCount = _stagedPfzCount;
          gMarineStore.meta.pfzIssued = m.pfzIssued;
          gMarineStore.meta.pfzUntil  = m.pfzUntil;
          _spotsArrived = true;
        }
      }
      delete _stagedBundle;
      delete[] _stagedCells;
      delete[] _stagedPfz;
      _stagedBundle    = nullptr;
      _stagedCells     = nullptr;
      _stagedPfz       = nullptr;
      _stagedCellCount = 0;
      _stagedPfzCount  = 0;
    }
    xSemaphoreGive(_syncMtx);
  }
  return completed;
}

bool DataSyncManager::saveToNvsCache(const MarineBundle& bundle, const RuntimePhase4Cell* cells, uint8_t cellCount) {
  NvsWeatherCacheBlob* blob = new (std::nothrow) NvsWeatherCacheBlob();
  if (!blob) return false;
  std::memset(blob, 0, sizeof(NvsWeatherCacheBlob));

  blob->magic       = kNvsWxMagic;
  blob->bundleBytes = bundle.bundleBytes;
  copyStr(blob->generatedAt, sizeof(blob->generatedAt), bundle.generatedAt);
  copyStr(blob->source, sizeof(blob->source), bundle.source);
  copyStr(blob->schemaVersion, sizeof(blob->schemaVersion), bundle.schemaVersion);
  blob->conditions  = bundle.conditions;

  const uint8_t nSpots = static_cast<uint8_t>((bundle.spotCount > 6) ? 6 : bundle.spotCount);
  blob->spotCount = nSpots;
  for (uint8_t i = 0; i < nSpots; ++i) {
    blob->spots[i] = bundle.spots[i];
  }

  const RuntimePhase4Cell* srcCells = (cells && cellCount > 0) ? cells : gMarineStore.cells;
  const uint8_t srcCnt = (cells && cellCount > 0) ? cellCount : gMarineStore.cellCount;
  const uint8_t nCells = (srcCnt > MAX_RUNTIME_CELLS) ? MAX_RUNTIME_CELLS : srcCnt;
  blob->cellCount = nCells;
  if (nCells > 0) {
    std::memcpy(blob->cells, srcCells, static_cast<size_t>(nCells) * sizeof(RuntimePhase4Cell));
  }

  const uint8_t* payloadStart = reinterpret_cast<const uint8_t*>(&blob->generatedAt[0]);
  const size_t   payloadLen   = sizeof(NvsWeatherCacheBlob) - offsetof(NvsWeatherCacheBlob, generatedAt);
  blob->crc32 = computeBlobCrc32(payloadStart, payloadLen);

  Preferences prefs;
  bool ok = false;
  if (prefs.begin("matsya_wx", false)) {
    const size_t written = prefs.putBytes("bundle_v3", blob, sizeof(NvsWeatherCacheBlob));
    prefs.end();
    ok = (written == sizeof(NvsWeatherCacheBlob));
  }
  delete blob;
  return ok;
}

bool DataSyncManager::loadFromNvsCache(MarineBundle& outBundle) {
  Preferences prefs;
  if (!prefs.begin("matsya_wx", true)) {
    return false;
  }
  const size_t len = prefs.getBytesLength("bundle_v3");
  if (len != sizeof(NvsWeatherCacheBlob)) {
    prefs.end();
    return false;
  }
  NvsWeatherCacheBlob* blob = new (std::nothrow) NvsWeatherCacheBlob();
  if (!blob) {
    prefs.end();
    return false;
  }
  const size_t got = prefs.getBytes("bundle_v3", blob, sizeof(NvsWeatherCacheBlob));
  prefs.end();

  if (got != sizeof(NvsWeatherCacheBlob) || blob->magic != kNvsWxMagic) {
    delete blob;
    return false;
  }
  const uint8_t* payloadStart = reinterpret_cast<const uint8_t*>(&blob->generatedAt[0]);
  const size_t   payloadLen   = sizeof(NvsWeatherCacheBlob) - offsetof(NvsWeatherCacheBlob, generatedAt);
  if (computeBlobCrc32(payloadStart, payloadLen) != blob->crc32) {
    Serial.println("[DataSync] NVS weather cache CRC mismatch; ignoring");
    delete blob;
    return false;
  }

  MarineBundle b;
  b.loaded      = true;
  b.fromSd      = false;
  b.fromNvs     = true;
  b.fromWifi    = false;
  b.bundleBytes = blob->bundleBytes;
  copyStr(b.generatedAt, sizeof(b.generatedAt), blob->generatedAt);
  copyStr(b.region, sizeof(b.region), "Maharashtra Coast");
  copyStr(b.source, sizeof(b.source), blob->source);
  copyStr(b.schemaVersion, sizeof(b.schemaVersion), blob->schemaVersion);
  b.conditions  = blob->conditions;
  // Across a cold reboot without RTC sync verification, mark cached forecast as stale for SafetyGate honesty
  b.conditions.isStale = true;

  const uint8_t nSpots = (blob->spotCount > 6) ? 6 : blob->spotCount;
  b.spotCount = nSpots;
  for (uint8_t i = 0; i < nSpots; ++i) {
    b.spots[i] = blob->spots[i];
  }
  if (blob->cellCount > 0 && blob->cellCount <= MAX_RUNTIME_CELLS) {
    std::memcpy(gMarineStore.cells, blob->cells, static_cast<size_t>(blob->cellCount) * sizeof(RuntimePhase4Cell));
    gMarineStore.cellCount = blob->cellCount;
  }

  outBundle = b;
  delete blob;
  return true;
}

void DataSyncManager::loadBuiltInFallback(MarineBundle& outBundle) {
  MarineBundle b;
  b.loaded      = true;
  b.bundleBytes = 0;
  b.fromSd      = false;
  b.fromNvs     = false;
  b.fromWifi    = false;
  copyStr(b.schemaVersion, sizeof(b.schemaVersion), BUNDLE_SCHEMA_VERSION);
  copyStr(b.generatedAt, sizeof(b.generatedAt), "2024-11-25 SNAPSHOT");
  copyStr(b.region, sizeof(b.region), "Maharashtra Coast");
  copyStr(b.source, sizeof(b.source), "CACHED_SNAPSHOT");

  // Verified baseline snapshot captured from Maharashtra Phase 4 / Open-Meteo / MUR SST / CMEMS
  // Marked hasLive*=false, hasCachedSnapshot=true, isStale=true so SafetyGate NEVER mistakes cached snapshot for live advisory
  b.conditions.hasLiveWave       = false;
  b.conditions.hasLiveWind       = false;
  b.conditions.hasLiveSst        = false;
  b.conditions.hasLiveCurrent    = false;
  b.conditions.hasCachedSnapshot = true;
  b.conditions.isStale           = true;
  b.conditions.sstC              = 28.2f;
  b.conditions.thermalFront      = true;
  b.conditions.current.speedKnots = 0.42f;
  b.conditions.current.dirDeg     = 205.0f;
  copyStr(b.conditions.current.cardinal, sizeof(b.conditions.current.cardinal), "SSW");
  b.conditions.waveHeightM       = 0.85f;
  b.conditions.wavePeriodS       = 7.2f;
  b.conditions.windSpeedKnots    = 9.8f; // 18.14 km/h captured in phase4_predictions_latest.json
  copyStr(b.conditions.windDir, sizeof(b.conditions.windDir), "NW");
  copyStr(b.conditions.tideState, sizeof(b.conditions.tideState), "CACHED EST");
  copyStr(b.conditions.optimalWindow, sizeof(b.conditions.optimalWindow), "05:30-09:30 IST");
  copyStr(b.conditions.safetyStatus, sizeof(b.conditions.safetyStatus), "NO_WARN_DATA");
  copyStr(b.conditions.forecastTime, sizeof(b.conditions.forecastTime), "2024-11-25 UTC");
  copyStr(b.conditions.validUntil, sizeof(b.conditions.validUntil), "SYNC REQUIRED");
  copyStr(b.conditions.sunriseIst, sizeof(b.conditions.sunriseIst), "06:51");
  copyStr(b.conditions.sunsetIst, sizeof(b.conditions.sunsetIst), "18:01");
  copyStr(b.conditions.advisorySource, sizeof(b.conditions.advisorySource), "CACHED_SNAPSHOT");

  struct DistSeed { const char* name; float waveM; float windKmh; };
  static const DistSeed kDistSeeds[5] = {
    { "Palghar",    1.10f, 20.4f },
    { "Mumbai",     0.98f, 18.9f },
    { "Raigad",     0.90f, 18.2f },
    { "Ratnagiri",  0.82f, 18.1f },
    { "Sindhudurg", 0.78f, 16.5f }
  };
  for (int i = 0; i < 5; ++i) {
    copyStr(b.conditions.districts[i].name, sizeof(b.conditions.districts[i].name), kDistSeeds[i].name);
    b.conditions.districts[i].waveM   = kDistSeeds[i].waveM;
    b.conditions.districts[i].windKmh = kDistSeeds[i].windKmh;
    b.conditions.districts[i].valid   = true;
  }

  auto makeSpot = [](const char* id, const char* name, const char* species,
                     double lat, double lon, uint8_t conf, float sst,
                     bool front, float depth, float curSpd, float curDir, const char* curCard) {
    Spot s;
    copyStr(s.id, sizeof(s.id), id);
    copyStr(s.name, sizeof(s.name), name);
    copyStr(s.species, sizeof(s.species), species);
    s.latitude      = lat;
    s.longitude     = lon;
    s.confidencePct = conf;
    s.sstC          = sst;
    s.thermalFront  = front;
    s.depthM        = depth;
    s.current.speedKnots = curSpd;
    s.current.dirDeg     = curDir;
    copyStr(s.current.cardinal, sizeof(s.current.cardinal), curCard);
    return s;
  };

  b.spotCount = 6;
  b.spots[0] = makeSpot("Z01", "Alibaug Outer Shelf", "ACTIVITY", 18.625, 72.625, 28, 28.2f, true,  38.0f, 0.42f, 205.0f, "SSW");
  b.spots[1] = makeSpot("Z02", "Mumbai Prongs Bank",  "ACTIVITY", 18.875, 72.675, 22, 28.1f, false, 32.0f, 0.40f, 200.0f, "SSW");
  b.spots[2] = makeSpot("Z03", "Murud Janjira Drop",  "ACTIVITY", 18.275, 72.650, 20, 28.3f, true,  41.0f, 0.44f, 208.0f, "SSW");
  b.spots[3] = makeSpot("Z04", "Ratnagiri Bank W",    "ACTIVITY", 16.950, 72.875, 26, 28.4f, true,  45.0f, 0.45f, 210.0f, "SSW");
  b.spots[4] = makeSpot("Z05", "Harnai Shelf Edge",   "ACTIVITY", 17.750, 72.625, 19, 28.2f, false, 44.0f, 0.41f, 202.0f, "SSW");
  b.spots[5] = makeSpot("Z06", "Malvan Reef North",   "ACTIVITY", 16.125, 73.125, 24, 28.5f, true,  36.0f, 0.38f, 198.0f, "SSW");
  outBundle = b;
}

#endif
