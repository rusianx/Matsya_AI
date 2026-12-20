// WebAssembly entry points for sim/index.html
#include "sim.h"
#include <string.h>
#include "../src/nav_engine.h"
using namespace mui;
#define API(name) extern "C" __attribute__((export_name(#name)))

static Sim s;
static Color px565[SCR_W * SCR_H];
static uint32_t rgba[SCR_W * SCR_H];
static uint8_t inbox[65536];
static std::string saved;

API(inbox_ptr) uint8_t* inbox_ptr() { return inbox; }
API(boot) void boot(uint32_t epoch, double lat, double lon) { s.boot(epoch, lat, lon); }
API(step) void step(uint32_t ms) { s.step(ms); }
API(buttons) void buttons(uint32_t m) { s.buttons((uint8_t)m); }
API(render) uint32_t* render() {
  s.render(px565);
  for (int i = 0; i < SCR_W * SCR_H; i++) {
    const uint32_t c = px565[i], r = c >> 11, g = c >> 5 & 63, b = c & 31;
    rgba[i] = 0xFF000000u | (b * 255 / 31) << 16 | (g * 255 / 63) << 8 | r * 255 / 31;
  }
  return rgba;
}
API(set) void set(int what, double v) {
  switch (what) {
    case 0: s.throttleKt = (float)v; break;
    case 1: s.wantHeading = (float)v; break;
    case 2: s.autoSteer = v != 0; break;
    case 3: s.gpsMode = (int)v; break;
    case 4: s.compassFitted = v != 0; break;
    case 5: s.sensors.batteryV = v > 0 ? (float)v : NAN; break;
    case 6: s.sensors.engineC = v > 0 ? (float)v : NAN; break;
    case 7: s.sensors.waterC = v > 0 ? (float)v : NAN; break;
    case 8: s.driftKt = (float)v; break;
    case 9: s.driftDeg = (float)v; break;
  }
}
API(get) double get(int what) {
  const MobState& m = gMarineFeatures.mob();
  switch (what) {
    case 0: return s.lat;
    case 1: return s.lon;
    case 2: return s.heading;
    case 3: return s.speedKt;
    case 4: return s.ui.view();
    case 5: return m.active;
    case 6: return s.ui.route().active();
    case 7: { const bool a = s.syncAsked; s.syncAsked = false; return a; }
    case 8: return s.epoch;
    case 10: return s.ui.trip().stage;
    case 11: return s.ui.trip().dest.lat;
    case 12: return s.ui.trip().dest.lon;
    case 13: return s.ui.hasHome();
    case 9: return gWx.has() ? (double)gWx.pack().generated : 0;
  }
  return 0;
}
// weather file in the inbox; keeps the old one if this is not valid
API(weather) int weather(uint32_t n) {
  if (!gWx.load(inbox, n)) return 0;
  s.write("wx", inbox, n);
  s.ui.weatherChanged();
  return 1;
}
API(weather_none) void weather_none() { gWx.clear(); gSimStore.erase("wx"); s.ui.weatherChanged(); }
API(weather_sample) void weather_sample(uint32_t epoch, double wave, double wind) {
  static WxPack p;
  makeSampleWeather(p, epoch, (float)wave, (float)wind);
  memcpy(inbox, &p, sizeof p);
  weather(sizeof p);
}
// A marine_bundle the page has read: one call per entry, then pkg_end. Names come through the inbox.
static SpotMeta pkgMeta;
static void pkgText(char* to, size_t n) { strncpy(to, (const char*)inbox, n - 1); to[n - 1] = 0; }
API(pkg_begin) void pkg_begin(uint32_t predicted, int stale, uint32_t zoneFrom, uint32_t zoneUntil, int cells, int zones, uint32_t chlAt) {
  pkgMeta = SpotMeta();
  pkgMeta.predictedAt = predicted; pkgMeta.inputsStale = stale != 0; pkgMeta.pfzIssued = zoneFrom; pkgMeta.pfzUntil = zoneUntil;
  pkgMeta.cellsSent = (uint16_t)cells; pkgMeta.zonesSent = (uint16_t)zones; pkgMeta.chlAt = chlAt; strcpy(pkgMeta.schema, "2.0"); pkgMeta.generatedAt = s.epoch; pkgMeta.synced = true; pkgMeta.syncedAt = s.epoch;
  gMarineStore.cellCount = gMarineStore.pfzCount = gMarineStore.namedCount = 0;
}
API(pkg_model) void pkg_model() { pkgText(pkgMeta.model, sizeof pkgMeta.model); }
API(pkg_mode) void pkg_mode() { pkgText(pkgMeta.mode, sizeof pkgMeta.mode); }
API(pkg_cell) void pkg_cell(double lat, double lon, int prob, int hab, int tier, int dist, int years, int chl) {
  if (gMarineStore.cellCount >= MAX_RUNTIME_CELLS) return;
  const RuntimePhase4Cell c = { (float)lat, (float)lon, (uint16_t)prob, (uint8_t)(hab < 0 ? HAB_UNKNOWN : hab), (uint8_t)tier, (uint16_t)dist, (uint8_t)years, (uint16_t)(chl < 0 ? CHL_UNKNOWN : chl) };
  gMarineStore.cells[gMarineStore.cellCount++] = c;
}
API(pkg_zone) void pkg_zone(double lat, double lon) {
  if (gMarineStore.pfzCount >= MAX_RUNTIME_PFZ) return;
  RuntimePfzPoint& p = gMarineStore.pfzPoints[gMarineStore.pfzCount++];
  pkgText(p.name, sizeof p.name); p.lat = (float)lat; p.lon = (float)lon;
}
API(pkg_spot) void pkg_spot(double lat, double lon, double depth, int conf) {  // inbox: id, zero, name
  if (gMarineStore.namedCount >= MAX_NAMED_SPOTS) return;
  RuntimeNamedSpot& q = gMarineStore.named[gMarineStore.namedCount++];
  q = RuntimeNamedSpot();
  pkgText(q.id, sizeof q.id);
  strncpy(q.name, (const char*)inbox + strlen((const char*)inbox) + 1, sizeof q.name - 1);
  q.lat = (float)lat; q.lon = (float)lon; q.depthM = (float)depth; q.confidencePct = (uint8_t)conf;
}
API(pkg_end) void pkg_end() { gMarineStore.meta = pkgMeta; s.ui.spotsChanged(true); }
// For trying the recommendation: the stored positions and scores as they are, dated one hour ago.
API(pkg_fresh) void pkg_fresh() {
  SpotMeta m = gMarineStore.meta;
  m.predictedAt = s.epoch - 3600; m.inputsStale = false; m.synced = true; m.syncedAt = s.epoch;
  gMarineStore.meta = m;
  s.ui.spotsChanged(true);
}
// For trying things out: put the boat somewhere else, as if it had been carried there.
API(place) void place(double lat, double lon) { s.lat = lat; s.lon = lon; s.speedKt = 0; }
API(sync_done) void sync_done(int ok) { s.syncDone(ok != 0, "No answer from the server"); }
// saved memory, so closing the page is a power cut too
API(store_save) uint32_t store_save() {
  saved.clear();
  for (SimStore::iterator i = gSimStore.begin(); i != gSimStore.end(); ++i) {
    const uint32_t k = (uint32_t)i->first.size(), n = (uint32_t)i->second.size();
    saved.append((const char*)&k, 4).append(i->first).append((const char*)&n, 4).append(i->second);
  }
  return (uint32_t)saved.size();
}
API(store_ptr) const char* store_ptr() { return saved.data(); }
API(store_load) void store_load(uint32_t n) {
  gSimStore.clear();
  for (uint32_t at = 0; at + 4 <= n;) {
    uint32_t k, v;
    memcpy(&k, inbox + at, 4); at += 4;
    if (k > n - at) break;
    const std::string key((const char*)inbox + at, k); at += k;
    if (n - at < 4) break;
    memcpy(&v, inbox + at, 4); at += 4;
    if (v > n - at) break;
    gSimStore[key].assign((const char*)inbox + at, v); at += v;
  }
}
API(store_clear) void store_clear() { gSimStore.clear(); }
