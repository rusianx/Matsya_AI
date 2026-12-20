#include "settings_store.h"

#include <cstring>

#ifdef ARDUINO
#include <Preferences.h>
#endif

namespace {
#if MATSYA_USE_PLOTTER
constexpr uint8_t THEME_CHOICES = 4;
#else
constexpr uint8_t THEME_CHOICES = 3;
#endif
void safeCopy(char* dst, size_t dstLen, const char* src) {
  if (!dst || dstLen == 0) return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  std::strncpy(dst, src, dstLen - 1);
  dst[dstLen - 1] = '\0';
}
}  // namespace

MarineSettings::MarineSettings() {
  resetDefaults();
}

void MarineSettings::resetDefaults() {
  theme             = 1;  // MATSYA_THEME_DARK (NIGHT)
  unitsNm           = false;
  speedKmh          = false;
  magDeclinationDeg = MAG_DECLINATION_DEG;

  showGrid      = true;
  showPfz       = true;
  showLanding   = true;
  showBathy     = true;
  showMpa       = true;
  showTrack     = true;
  showWaypoints = true;
  showBoat      = true;

  autoSyncEnabled = false;
  syncRetryMin    = 30;
  maxWaveM        = 2.2f;
  maxWindKnots    = 22.0f;
  minCoastWarnKm  = 0.6f;
  maxHdopWarn     = 3.5f;
  gpsStaleSec     = 15;
  anchorRadiusM   = 50.0f;

  marathi = tempF = pressMbar = false;
  depthUnit = 0;
  homeIdx = 0;
  homeKind = 0;
  homeLat = homeLon = 0;
  showLimits = true;
  showSoundings = showHazards = true;
  spotMask    = 31;
  spotNames   = spotGrid = true;
  spotScores  = spotByScore = false;

  safeCopy(wifiSsid, sizeof(wifiSsid), MATSYA_WIFI_SSID);
  safeCopy(wifiPass, sizeof(wifiPass), MATSYA_WIFI_PASS);
  safeCopy(syncUrl,  sizeof(syncUrl),  MATSYA_SYNC_URL);
}

#ifdef ARDUINO

static constexpr const char* kCfgNs = "matsya_cfg";
static constexpr uint8_t     kCfgSchemaVer = 2;

bool SettingsStore::load(MarineSettings& out) {
  out.resetDefaults();
  Preferences prefs;
  if (!prefs.begin(kCfgNs, true)) {
    return false;
  }

  const uint8_t ver = prefs.getUChar("cfg_ver", 1);
  out.theme             = prefs.getUChar("theme", out.theme) % THEME_CHOICES;
  out.unitsNm           = prefs.getBool("units_nm", out.unitsNm);
  out.speedKmh          = prefs.getBool("spd_kmh", out.speedKmh);
  out.magDeclinationDeg = prefs.getFloat("mag_decl", out.magDeclinationDeg);

  out.showGrid      = prefs.getBool("lyr_grid", out.showGrid);
  out.showPfz       = prefs.getBool("lyr_pfz", out.showPfz);
  out.showLanding   = prefs.getBool("lyr_land", out.showLanding);
  out.showBathy     = prefs.getBool("lyr_bathy", out.showBathy);
  out.showMpa       = prefs.getBool("lyr_mpa", out.showMpa);
  out.showTrack     = prefs.getBool("lyr_trk", out.showTrack);
  out.showWaypoints = prefs.getBool("lyr_wpt", out.showWaypoints);
  out.showBoat      = prefs.getBool("lyr_boat", out.showBoat);

  out.autoSyncEnabled = prefs.getBool("auto_sync", out.autoSyncEnabled);
  out.syncRetryMin    = prefs.getUShort("sync_min", out.syncRetryMin);
  out.maxWaveM        = prefs.getFloat("w_wave", out.maxWaveM);
  out.maxWindKnots    = prefs.getFloat("w_wind", out.maxWindKnots);
  out.minCoastWarnKm  = prefs.getFloat("w_coast", out.minCoastWarnKm);
  out.maxHdopWarn     = prefs.getFloat("w_hdop", out.maxHdopWarn);
  out.gpsStaleSec     = prefs.getUShort("w_gps_s", out.gpsStaleSec);
  out.anchorRadiusM   = prefs.getFloat("anc_rad", out.anchorRadiusM);

  out.marathi       = prefs.getBool("lang_mr", out.marathi);
  out.tempF         = prefs.getBool("u_tempf", out.tempF);
  out.pressMbar     = prefs.getBool("u_mbar", out.pressMbar);
  out.depthUnit     = prefs.getUChar("u_depth", out.depthUnit) % 3;
  out.homeIdx       = prefs.getUChar("home", out.homeIdx);
  out.homeKind      = prefs.getUChar("home_kind", out.homeKind) % 3;
  out.homeLat       = prefs.getDouble("home_la", out.homeLat);
  out.homeLon       = prefs.getDouble("home_lo", out.homeLon);
  out.showLimits    = prefs.getBool("lyr_lim", out.showLimits);
  out.showSoundings = prefs.getBool("lyr_snd", out.showSoundings);
  out.showHazards   = prefs.getBool("lyr_haz", out.showHazards);
  out.spotMask      = prefs.getUChar("sp_mask", out.spotMask) & 31;
  out.spotNames     = prefs.getBool("sp_name", out.spotNames);
  out.spotGrid      = prefs.getBool("sp_grid", out.spotGrid);
  out.spotScores    = prefs.getBool("sp_score", out.spotScores);
  out.spotByScore   = prefs.getBool("sp_best", out.spotByScore);

  String sSsid = prefs.getString("w_ssid", out.wifiSsid);
  String sPass = prefs.getString("w_pass", out.wifiPass);
  String sUrl  = prefs.getString("sync_url", out.syncUrl);
  if (!sSsid.isEmpty()) safeCopy(out.wifiSsid, sizeof(out.wifiSsid), sSsid.c_str());
  if (!sPass.isEmpty()) safeCopy(out.wifiPass, sizeof(out.wifiPass), sPass.c_str());
  if (!sUrl.isEmpty())  safeCopy(out.syncUrl,  sizeof(out.syncUrl),  sUrl.c_str());

  prefs.end();
  if (ver < kCfgSchemaVer) {
    out.theme = 1;  // Migrate existing NVS devices cleanly to Dark Mode
    SettingsStore::save(out);
  }
  return true;
}

bool SettingsStore::save(const MarineSettings& in) {
  Preferences prefs;
  if (!prefs.begin(kCfgNs, false)) {
    return false;
  }

  prefs.putUChar("cfg_ver", kCfgSchemaVer);
  prefs.putUChar("theme", in.theme % THEME_CHOICES);
  prefs.putBool("units_nm", in.unitsNm);
  prefs.putBool("spd_kmh", in.speedKmh);
  prefs.putFloat("mag_decl", in.magDeclinationDeg);

  prefs.putBool("lyr_grid", in.showGrid);
  prefs.putBool("lyr_pfz", in.showPfz);
  prefs.putBool("lyr_land", in.showLanding);
  prefs.putBool("lyr_bathy", in.showBathy);
  prefs.putBool("lyr_mpa", in.showMpa);
  prefs.putBool("lyr_trk", in.showTrack);
  prefs.putBool("lyr_wpt", in.showWaypoints);
  prefs.putBool("lyr_boat", in.showBoat);

  prefs.putBool("auto_sync", in.autoSyncEnabled);
  prefs.putUShort("sync_min", in.syncRetryMin);
  prefs.putFloat("w_wave", in.maxWaveM);
  prefs.putFloat("w_wind", in.maxWindKnots);
  prefs.putFloat("w_coast", in.minCoastWarnKm);
  prefs.putFloat("w_hdop", in.maxHdopWarn);
  prefs.putUShort("w_gps_s", in.gpsStaleSec);
  prefs.putFloat("anc_rad", in.anchorRadiusM);

  prefs.putBool("lang_mr", in.marathi);
  prefs.putBool("u_tempf", in.tempF);
  prefs.putBool("u_mbar", in.pressMbar);
  prefs.putUChar("u_depth", in.depthUnit);
  prefs.putUChar("home", in.homeIdx);
  prefs.putUChar("home_kind", in.homeKind);
  prefs.putDouble("home_la", in.homeLat);
  prefs.putDouble("home_lo", in.homeLon);
  prefs.putBool("lyr_lim", in.showLimits);
  prefs.putBool("lyr_snd", in.showSoundings);
  prefs.putBool("lyr_haz", in.showHazards);
  prefs.putUChar("sp_mask", in.spotMask);
  prefs.putBool("sp_name", in.spotNames);
  prefs.putBool("sp_grid", in.spotGrid);
  prefs.putBool("sp_score", in.spotScores);
  prefs.putBool("sp_best", in.spotByScore);

  prefs.putString("w_ssid", in.wifiSsid);
  prefs.putString("w_pass", in.wifiPass);
  prefs.putString("sync_url", in.syncUrl);

  prefs.end();
  return true;
}

#else
bool SettingsStore::load(MarineSettings& out) {
  out.resetDefaults();
  return true;
}
bool SettingsStore::save(const MarineSettings&) {
  return true;
}
#endif
