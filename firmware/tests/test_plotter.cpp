// Host tests for the plotter. They drive the real UI code through the simulated boat.
//   python firmware/sim/build_sim.py --test
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "../sim/sim.h"
#include "../src/nav_engine.h"
using namespace mui;

static int gFail = 0, gChecks = 0;
#define CHECK(c) do { gChecks++; if (!(c)) { gFail++; printf("  FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define NEAR(a, b, e) do { gChecks++; const double x_ = (a), y_ = (b); if (!(fabs(x_ - y_) <= (e))) { gFail++; printf("  FAIL line %d: %s = %g, expected %g\n", __LINE__, #a, x_, y_); } } while (0)
static void test(const char* n, void (*f)()) { const int b = gFail; f(); printf("%s %s\n", gFail == b ? "ok  " : "FAIL", n); }

static Sim s;
static Color px[SCR_W * SCR_H];
static std::vector<std::string> seen;
static void tap(const char* t, int, int) { seen.push_back(t); }
static void look() { seen.clear(); gTextTap = tap; s.render(px); gTextTap = nullptr; }
static bool shows(const char* t) { for (const std::string& x : seen) if (x.find(t) != std::string::npos) return true; return false; }

#ifdef HAVE_JSON
#include <fstream>
#include <sstream>
#include "../src/spot_bundle.h"
static const char* gBundleFile = nullptr;
#endif
#include <map>
#include "../src/plotter/flash_store.h"
#include <fstream>
#include <sstream>

static const uint32_t E0 = 1795000000u;
static const double LA = 18.62, LO = 72.70;  // open water off Alibag
static void weather(float wave, float wind, uint32_t e = 0) { static WxPack p; makeSampleWeather(p, e ? e : s.epoch, wave, wind); gWx.load(&p, sizeof p); s.ui.weatherChanged(); }
static void boot(bool wx = true) {
  gSimStore.clear();
  s.throttleKt = 0; s.wantHeading = s.heading = 270; s.autoSteer = false; s.compassFitted = true; s.gpsMode = GPS_OK; s.driftKt = 0; s.sensors = SensorInputs();
  s.buttons(0);
  s.boot(E0, LA, LO);
  if (wx) weather(1.0f, 10);
  s.step(6000);
}
static void press(uint8_t b, uint32_t t = 80) { s.buttons(b); s.step(t); s.buttons(0); s.step(120); }
static void powerCut() { const double a = s.lat, o = s.lon; s.boot(s.epoch + 60, a, o); }
static void openAct(int harbourRow) { s.ui.show(V_PLACES); for (int i = 0; i < harbourRow; i++) press(B_DOWN); press(B_OK); }

static void tButtons() {
  Buttons b;
  int n[8] = {};
  uint32_t t = 0;
  auto run = [&](uint8_t raw, uint32_t ms) { for (uint32_t e = t + ms; t < e; t += 10) n[b.poll(raw, t)]++; };
  run(0, 100); run(B_OK, 100); run(0, 100); CHECK(n[K_OK] == 1 && n[K_OK_HOLD] == 0);
  run(B_OK, 1500); run(0, 100); CHECK(n[K_OK] == 1 && n[K_OK_HOLD] == 1);
  run(B_PAGE, 10); run(0, 100); CHECK(n[K_PAGE] == 0);  // bounce
  run(B_DOWN, 1100); run(0, 100); CHECK(n[K_DOWN] >= 4);  // repeats while held
  memset(n, 0, sizeof n);
  run(B_UP, 60); run(B_UP | B_DOWN, 1300); run(0, 200); CHECK(n[K_MOB] == 0); CHECK(n[K_UP] + n[K_DOWN] == 0);  // let go early: nothing
  run(B_UP, 60); run(B_UP | B_DOWN, 4000); run(0, 200); CHECK(n[K_MOB] == 1); CHECK(n[K_UP] + n[K_DOWN] == 0);  // once only
}
static void tRoute() {
  Route r;
  Place a, b; a.lat = 18.7; a.lon = 72.7; b.lat = 18.8; b.lon = 72.7;
  r.start(a, true, 18.6, 72.7); CHECK(r.append(b));
  r.update(18.65, 72.71);
  NEAR(r.xte(), 1054, 15);  // east of a northbound line = right = positive
  r.update(18.65, 72.69); NEAR(r.xte(), -1054, 15);
  NEAR(r.legM(), 5660, 40); NEAR(r.totalM(), 5660 + 11120, 80);
  CHECK(r.update(18.6995, 72.7) == Route::LEG_DONE); CHECK(r.leg() == 1);
  CHECK(r.update(18.7995, 72.7) == Route::NOTHING); CHECK(r.active());  // the last point is settled by Arrival, with several fixes
  r.finish(); CHECK(!r.active());
  for (int i = 0; i < 12; i++) r.append(a);
  CHECK(r.count() == Route::MAX);
}
static void tChart() {
  CHECK(chartIsLand(19.07, 72.88)); CHECK(chartIsLand(18.52, 73.85)); CHECK(!chartIsLand(18.62, 72.70)); CHECK(!chartIsLand(17.0, 72.5));
  int lo, hi;
  CHECK(chartDepthBand(18.62, 72.70, lo, hi)); CHECK(hi > 0 && hi <= 50);
  CHECK(chartDepthBand(19.5, 71.5, lo, hi)); CHECK(hi == 100 || hi == 50);  // shelf north of where the 200 m line leaves the chart
  CHECK(!chartDepthBand(19.07, 72.88, lo, hi)); CHECK(!chartDepthBand(18.6, 70.95, lo, hi));
  // every spot depth must sit in the band drawn under it, give or take the grid
  int bad = 0, n = 0;
  for (int i = 0; i < kSoundingCount; i++) {
    const Sounding& q = kSoundings[i];
    if (!chartDepthBand(CH_LAT0 + q.la * CH_LATS / 65535, CH_LON0 + q.lo * CH_LONS / 65535, lo, hi)) continue;
    n++;
    if (q.m < lo * 0.6f - 3 || (hi && q.m > hi * 1.4f + 3)) bad++;
  }
  CHECK(n > 6000); CHECK(bad < n / 50);
  if (bad >= n / 50) printf("  %d of %d soundings outside their band\n", bad, n);
  const GeoPt sea = { 18.62, 72.70 }, pune = { 18.52, 73.85 }, sea2 = { 18.2, 72.6 };
  CHECK(chartLandHit(sea, sea2) < 0); const float m = chartLandHit(sea, pune); CHECK(m > 10000 && m < 25000);
  for (int i = 0; i < LANDING_CENTRE_COUNT; i++) CHECK(chartCovers(kLandingCentres[i].lat, kLandingCentres[i].lon));
}
static void tWeather() {
  static WxPack p;
  makeSampleWeather(p, E0, 1, 10);
  Weather w; float v;
  CHECK(!w.at(WX_AIR, E0, v)); CHECK(w.warning(E0) == WARN_UNKNOWN);
  CHECK(w.load(&p, sizeof p));
  p.v[1][WX_WIND][30]++; CHECK(!w.load(&p, sizeof p)); p.v[1][WX_WIND][30]--;  // one changed bit is refused
  CHECK(!w.load(&p, sizeof p - 4));
  // hour selection, including the hours around midnight UTC (05:30 IST) and midnight IST
  for (int h = 0; h < WX_HOURS; h++) p.v[1][WX_WIND][h] = (int16_t)(h * 10);
  p.v[1][WX_WAVE][24] = WX_NA;
  p.crc = crc32(&p, offsetof(WxPack, crc));
  CHECK(w.load(&p, sizeof p)); w.setPlace(18.95, 72.65);
  for (int h = 0; h < WX_HOURS; h++) { CHECK(w.at(WX_WIND, p.t0 + h * 3600, v) && v == h); CHECK(w.at(WX_WIND, p.t0 + h * 3600 + 3599, v) && v == h); }
  CHECK(!w.at(WX_WIND, p.t0 - 1, v)); CHECK(!w.at(WX_WIND, p.t0 + WX_HOURS * 3600, v));  // never past the end
  CHECK(!w.at(WX_WAVE, E0, v)); CHECK(w.at(WX_WAVE, E0 + 3600, v));  // a missing hour stays missing
  CHECK(!w.stale(E0)); CHECK(w.stale(p.generated + 13 * 3600)); CHECK(w.warning(E0) == WARN_NONE); CHECK(w.warning(p.generated + 13 * 3600) == WARN_UNKNOWN);
  p.warn = WARN_SEVERE; p.warnUntil = E0 + 3600; p.crc = crc32(&p, offsetof(WxPack, crc)); w.load(&p, sizeof p);
  CHECK(w.warning(E0) == WARN_SEVERE); CHECK(w.warning(E0 + 7200) == WARN_UNKNOWN);
  uint32_t r, t;
  sunTimes(18.95, 72.83, 1797654000u, r, t);  // 19 Dec 2026, Mumbai: about 07:05 and 18:05
  char b[8]; fClock(b, 8, r); CHECK(!strncmp(b, "07:0", 4)); fClock(b, 8, t); CHECK(!strncmp(b, "18:0", 4));
}
static void tMissing() {
  boot(false);
  s.ui.show(V_WX); look();
  CHECK(shows("N/A")); CHECK(shows("Warnings not checked")); CHECK(shows("No data. Sync at harbour.")); CHECK(!shows("No official warning"));
  s.ui.show(V_WX_DETAIL); s.ui.setWxPage(G_WIND, 0); look(); CHECK(shows("Not checked")); CHECK(!shows("Within limit"));
  s.ui.setWxPage(G_WIND, 1); look(); CHECK(shows("N/A"));
  s.ui.setWxPage(G_TEMP, 0); look(); CHECK(shows("Sensor unavailable")); CHECK(!shows("Measured"));
  boot(); s.ui.show(V_WX_DETAIL); s.ui.setWxPage(G_TEMP, 0); look(); CHECK(shows("28.")); CHECK(shows("Sensor unavailable")); CHECK(!shows("Measured"));  // the forecast never stands in for a probe
  s.sensors.engineC = 71.5f; s.step(500); look(); CHECK(shows("71.5")); CHECK(shows("Measured"));
  // an old pack keeps its values but is never called safe
  boot(); weather(1, 10, s.epoch - 20 * 3600); s.step(1000); s.ui.show(V_WX_DETAIL); s.ui.setWxPage(G_WAVE, 0); look(); CHECK(shows("OLD")); CHECK(shows("Not checked")); CHECK(!shows("Within limit"));
}
static void tGpsLost() {
  boot(); s.throttleKt = 6; s.step(10000);
  openAct(3); press(B_OK); CHECK(s.ui.view() == V_CHECK); press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 1000);
  CHECK(s.ui.route().active()); CHECK(s.ui.view() == V_EXP); s.ui.show(V_STEER);
  look(); CHECK(shows("To go")); CHECK(!shows("GPS LOST"));
  s.gpsMode = GPS_LOST; s.step(3000); look();
  CHECK(shows("GPS LOST")); CHECK(shows("Hold your heading")); CHECK(!shows(" kt")); CHECK(!shows("Bearing"));
  s.ui.show(V_CHART); look(); CHECK(shows("GPS LOST")); CHECK(shows("--"));
  const double d = gMarineFeatures.trip().distanceMeters; s.step(60000); NEAR(gMarineFeatures.trip().distanceMeters, d, 0.01);
  s.gpsMode = GPS_OK; s.step(1500); look(); CHECK(shows("GPS restored"));
}
static void tMob() {
  static const View v[] = { V_CHART, V_STEER, V_WX, V_DATA, V_PLACES, V_OPTIONS, V_PAN, V_CHART_MENU, V_WX_DETAIL, V_DATA_DETAIL, V_LAYERS, V_LIMITS, V_SYNC, V_COMPASS, V_ANCHOR, V_ALERTS, V_CONFIRM };
  for (View q : v) { boot(); s.ui.show(q); press(B_UP | B_DOWN, 1800); CHECK(gMarineFeatures.mob().active); CHECK(s.ui.view() == V_MOB); }
  const double la = gMarineFeatures.mob().lat;
  NEAR(la, s.lat, 1e-4);
  s.throttleKt = 8; s.wantHeading = 180; s.step(60000); press(B_UP | B_DOWN, 1800); NEAR(gMarineFeatures.mob().lat, la, 1e-9);  // a second press never moves it
  look(); CHECK(shows("PERSON OVERBOARD")); CHECK(shows(" m"));
  for (uint8_t b : { (uint8_t)B_OK, (uint8_t)B_PAGE, (uint8_t)B_OK, (uint8_t)B_UP }) press(b);
  CHECK(gMarineFeatures.mob().active);
  for (int i = 0; i < V_ROOTS; i++) { s.ui.show((View)i); look(); CHECK(shows("PERSON OVERBOARD")); }
  powerCut(); s.step(6000); CHECK(gMarineFeatures.mob().active); NEAR(gMarineFeatures.mob().lat, la, 1e-9);
  if (s.ui.view() != V_MOB) { s.ui.show(V_MOB); }
  press(B_OK, 1000); CHECK(s.ui.view() == V_CONFIRM); CHECK(gMarineFeatures.mob().active); press(B_OK); CHECK(gMarineFeatures.mob().active);
  press(B_OK, 1000); CHECK(!gMarineFeatures.mob().active);
  // never a made-up position
  gSimStore.clear(); s.gpsMode = GPS_LOST; s.boot(E0, LA, LO); s.step(5000); press(B_UP | B_DOWN, 1800);
  CHECK(gMarineFeatures.mob().active && !gMarineFeatures.mob().posKnown); look(); CHECK(shows("No position was saved"));
}
static void tTrip() {
  boot(); s.throttleKt = 7; s.wantHeading = 200; s.step(600000);
  const TripStats& t = gMarineFeatures.trip();
  NEAR(t.distanceMeters, 7 * 0.51444 * 600, 60); NEAR(t.avgSogKnots, 7, 0.3); CHECK(t.movingSec <= t.totalSec);
  openAct(2); press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 1000);
  CHECK(s.ui.route().active());
  s.step(120000);
  const double d = t.distanceMeters; const size_t tp = gMarineFeatures.trackCount();
  powerCut(); s.step(4500); CHECK(s.ui.view() == V_RESUME); look(); CHECK(shows("Carry on"));
  press(B_OK); NEAR(gMarineFeatures.trip().distanceMeters, d, 300); CHECK(s.ui.route().active()); { const size_t got = gMarineFeatures.trackCount(); CHECK(got + 20 >= tp); }  // saved every 3 minutes
  s.step(120000);
  powerCut(); s.step(4500); CHECK(s.ui.view() == V_RESUME); press(B_PAGE);
  CHECK(!s.ui.route().active()); CHECK(gMarineFeatures.trip().distanceMeters < 50); CHECK(s.ui.tripsSaved() == 1);
  powerCut(); s.step(4500); CHECK(s.ui.tripsSaved() == 1);
  // lying still must not add distance
  boot(); s.step(1800000); CHECK(gMarineFeatures.trip().distanceMeters < 20); CHECK(gMarineFeatures.trip().movingSec < 30);
}
static void tAlerts() {
  boot(); weather(3.0f, 12); s.step(1500); CHECK(s.ui.view() == V_ALERT); look(); CHECK(shows("High waves")); CHECK(shows("Your limit"));
  press(B_OK); for (int i = 0; i < 4 && s.ui.view() == V_ALERT; i++) press(B_OK);
  for (int i = 0; i < V_ROOTS; i++) { s.ui.show((View)i); s.step(600); look(); CHECK(shows("High waves")); }  // seen, but not gone
  weather(0.8f, 8); s.step(1500); s.ui.show(V_CHART); look(); CHECK(!shows("High waves"));
  boot(); s.sensors.batteryV = 11.5f; s.step(1500); look(); CHECK(shows("Battery low"));
  boot(); s.compassFitted = false; s.step(8000); look(); CHECK(shows("Compass not working"));
  boot(false); s.step(1500); look(); CHECK(shows("No weather data"));
  static WxPack p; makeSampleWeather(p, s.epoch, 1, 10); p.warn = WARN_SEVERE; p.warnUntil = s.epoch + 86400; strcpy(p.warnText, "Squally weather"); p.crc = crc32(&p, offsetof(WxPack, crc));
  boot(); gWx.load(&p, sizeof p); s.step(1500); CHECK(s.ui.view() == V_ALERT); look(); CHECK(shows("Official warning")); CHECK(shows("Squally weather"));
  // steaming at the shore
  boot(); s.boot(E0, 18.62, 72.835); weather(1, 10); s.throttleKt = 8; s.heading = s.wantHeading = 90; bool land = false;
  for (int i = 0; i < 1200 && !land; i++) { s.step(1000); look(); land = shows("Land ahead"); }
  CHECK(land); CHECK(!chartIsLand(s.lat, s.lon) && s.speedKt > 5);  // before hitting it
  // a question on screen must not hide a danger
  boot(); s.throttleKt = 7; s.step(120000); weather(3.0f, 12); s.write("wx", &gWx.pack(), sizeof(WxPack)); powerCut(); s.step(5000); CHECK(s.ui.view() == V_RESUME); look(); CHECK(shows("High waves")); CHECK(shows("Carry on"));
}
static void tNoAccidents() {
  boot(); s.throttleKt = 6; s.step(60000);
  const double d = gMarineFeatures.trip().distanceMeters;
  s.ui.show(V_DATA_DETAIL); s.ui.setDataPage(0); press(B_OK); CHECK(s.ui.view() == V_DATA_DETAIL); press(B_OK, 1000); CHECK(s.ui.view() == V_CONFIRM);
  press(B_OK); press(B_UP); CHECK(gMarineFeatures.trip().distanceMeters >= d);
  press(B_PAGE); CHECK(s.ui.view() == V_DATA_DETAIL);
  // Page walks all six sections and returns; holding it always reaches the chart
  s.ui.show(V_CHART); for (int i = 1; i <= V_ROOTS; i++) { press(B_PAGE); CHECK(s.ui.view() == i % V_ROOTS); }
  for (int v = 0; v < V_COUNT; v++) if (v != V_ALERT && v != V_RESUME) { s.ui.show((View)v); press(B_PAGE, 1000); CHECK(s.ui.view() == V_CHART); }
}
// ---------------------------------------------------------------- fishing spots
static const uint32_t ED = PHASE4_PREDICTED_AT + 24 * 86400;  // 24 days after the built-in prediction
static void bootSpots(uint32_t e = ED, double la = LA, double lo = LO) {
  boot(); gSimStore.clear(); s.boot(e, la, lo); weather(1.0f, 10, e); s.step(6000);
  for (int i = 0; i < 4 && s.ui.view() == V_ALERT; i++) press(B_OK);
}
static SpotView chosen() { SpotView v = {}; CHECK(spotAt(s.ui.spotChosen(), v)); return v; }
// What a sync does on the device: new predictions into the store, then tell the plotter.
static void syncSpots(uint32_t predicted, bool stale, int zones = 0, uint32_t until = 0) {
  SpotMeta m; m.predictedAt = predicted; m.inputsStale = stale; m.synced = true; m.syncedAt = s.epoch; m.pfzIssued = predicted; m.pfzUntil = until;
  gMarineStore.meta = m;
  gMarineStore.pfzCount = (uint8_t)zones;
  for (int i = 0; i < zones; i++) { RuntimePfzPoint& p = gMarineStore.pfzPoints[i]; strcpy(p.name, kPfzSamples[i].name); p.lat = kPfzSamples[i].lat; p.lon = kPfzSamples[i].lon; }
  gMarineStore.namedCount = 2;  // one is the best cell again, one is a place of its own
  static const RuntimeNamedSpot q[2] = { { "C01", "Cell #1", 17.375f, 72.375f, 0, 28 }, { "W07", "Angria Bank west", 16.6f, 72.0f, 22, 40 } };
  memcpy(gMarineStore.named, q, sizeof q);
  for (int i = 0; i < gMarineStore.cellCount; i++) gMarineStore.cells[i].chlX100 = (uint16_t)(i % 5 ? i * 11 : 1000);
  gMarineStore.meta.chlAt = predicted - 40 * 86400; gMarineStore.meta.generatedAt = s.epoch; strcpy(gMarineStore.meta.schema, "2.0");
  strcpy(gMarineStore.meta.mode, "seasonal_climatology"); strcpy(gMarineStore.meta.model, "Phase4_SpatioOcean_v1");
  gMarineStore.meta.cellsSent = gMarineStore.cellCount; gMarineStore.meta.zonesSent = (uint16_t)zones;
  s.ui.spotsChanged(true); s.step(200);
}
static bool markedAt(int i) { for (int k = 0; k < s.ui.marks(); k++) if (s.ui.mark(k).i == i) return true; return false; }

static void tSpotsOnMap() {
  bootSpots();
  int sea = 0;
  for (int i = 0; i < PHASE4_CELL_COUNT; i++) sea += chartCovers(kPhase4Cells[i].lat, kPhase4Cells[i].lon) && !chartIsLand(kPhase4Cells[i].lat, kPhase4Cells[i].lon);
  CHECK(sea > 70 && sea < PHASE4_CELL_COUNT); CHECK(s.ui.spotsShown() == sea);
  printf("  %d of %d built-in predictions are on charted water\n", sea, (int)PHASE4_CELL_COUNT);
  s.ui.show(V_CHART); look(); CHECK(s.ui.marks() >= 4);  // there on the first screen after switching on
  // over all of the coast every spot is drawn once, alone or counted in a group, and markers never touch
  for (int z = 0; z < ZOOMS; z++) {
    s.ui.show(V_CHART); s.ui.setZoom(z); look();
    int total = 0;
    for (int k = 0; k < s.ui.marks(); k++) {
      const Plotter::SpotMark& a = s.ui.mark(k);
      total += a.n;
      for (int j = 0; j < k; j++) CHECK(abs(a.x - s.ui.mark(j).x) >= 29 || abs(a.y - s.ui.mark(j).y) >= 29);
      // position: boat in the middle of the map, 105.6 km per degree east and 110.57 north
      SpotView v; spotAt(a.i, v);
      NEAR(a.x, 120 + (v.lon - s.lon) * 105.6 * kZoom[z], 2); NEAR(a.y, (CARD_Y + 50) / 2.0 - (v.lat - s.lat) * 110.57 * kZoom[z], 3);
      if (z <= 6) CHECK(a.n == 1);  // zoomed in, every spot stands alone
    }
    if (z == ZOOMS - 1) { CHECK(total > s.ui.spotsShown() * 3 / 4); CHECK(s.ui.marks() < total); }
  }
  // panning moves markers with the map
  s.ui.show(V_CHART); s.ui.setZoom(6); look(); const int i = s.ui.mark(0).i, x = s.ui.mark(0).x; s.ui.show(V_PAN); look(); press(B_OK, 1000); press(B_DOWN); look();
  bool found = false; for (int k = 0; k < s.ui.marks(); k++) if (s.ui.mark(k).i == i) { found = true; NEAR(s.ui.mark(k).x, x - 24, 1); } CHECK(found);
}
static void tSpotChoose() {
  bootSpots(); s.ui.show(V_CHART); const int z0 = s.ui.zoom();
  CHECK(s.ui.recommendState() == RS_OLD);  // nothing to recommend, so OK explores
  press(B_OK); CHECK(s.ui.view() == V_SPOTS); const int first = s.ui.spotChosen(), n = s.ui.spotsInOrder(); CHECK(first == s.ui.spotInOrder(0)); CHECK(n == NEAR_MAX);
  look(); CHECK(shows("STALE")); CHECK(shows("Select")); CHECK(shows("%"));
  press(B_DOWN); CHECK(s.ui.spotChosen() == s.ui.spotInOrder(1)); press(B_UP); CHECK(s.ui.spotChosen() == first);
  press(B_UP); CHECK(s.ui.spotChosen() == s.ui.spotInOrder(n - 1));  // wraps
  press(B_DOWN);
  // each spot in turn, nearest first, always on screen together with the boat, always the one ringed
  double last = -1;
  for (int k = 0; k < n; k++) {
    const SpotView v = chosen(); const double d = NavMath::haversineDistanceMeters(s.lat, s.lon, v.lat, v.lon);
    CHECK(d >= last); last = d; look();
    int rings = 0; for (int j = 0; j < s.ui.marks(); j++) if (s.ui.mark(j).sel) { rings++; CHECK(s.ui.mark(j).i == s.ui.spotChosen()); CHECK(s.ui.mark(j).x > 15 && s.ui.mark(j).x < 225 && s.ui.mark(j).y > 35 && s.ui.mark(j).y < PANEL_Y - 10); }
    CHECK(rings == 1); press(B_DOWN);
  }
  CHECK(s.ui.spotChosen() == first);
  int closer = 0; for (int i = 0; i < PHASE4_CELL_COUNT; i++) { SpotView v; spotAt(i, v); if (chartCovers(v.lat, v.lon) && !chartIsLand(v.lat, v.lon) && NavMath::haversineDistanceMeters(s.lat, s.lon, v.lat, v.lon) <= last + 1) closer++; }
  CHECK(closer == n);  // they really are the nearest ones
  press(B_PAGE); CHECK(s.ui.view() == V_CHART); CHECK(s.ui.following()); CHECK(s.ui.zoom() == z0);  // the skipper's view is back
  press(B_OK); CHECK(s.ui.spotChosen() == first); press(B_DOWN); const SpotView v = chosen(); press(B_OK); CHECK(s.ui.view() == V_CHECK); look(); CHECK(shows("Details")); CHECK(shows("Others")); CHECK(shows("STALE"));
  press(B_UP); CHECK(s.ui.view() == V_SPOT);
  char id[8]; spotId(v.lat, v.lon, id, sizeof id); look(); CHECK(shows(id) ); CHECK(shows("GO TO SPOT")); CHECK(shows("Habitat score"));
  press(B_OK); CHECK(s.ui.view() == V_CHECK); press(B_PAGE); CHECK(s.ui.view() == V_SPOTS); CHECK(chosen().lat == v.lat); press(B_PAGE); CHECK(s.ui.view() == V_CHART);
  press(B_OK, 1000); CHECK(s.ui.view() == V_CHART_MENU); press(B_PAGE);
  // overboard works in the middle of choosing
  for (View q : { V_SPOTS, V_PAN, V_CHECK, V_SPOT, V_SPOTSET }) {
    bootSpots(); press(B_OK); if (q == V_PAN) press(B_OK, 1000); if (q == V_CHECK || q == V_SPOT) press(B_OK); if (q == V_SPOT) press(B_UP); if (q == V_SPOTSET) s.ui.show(q);
    CHECK(s.ui.view() == q); const int c = s.ui.spotChosen(); press(B_UP | B_DOWN, 1800); CHECK(gMarineFeatures.mob().active); CHECK(s.ui.view() == V_MOB); CHECK(s.ui.spotChosen() == c); CHECK(s.ui.following()); CHECK(!s.ui.route().active());
  }
  // all names differ
  std::vector<std::string> ids;
  for (int i = 0; i < PHASE4_CELL_COUNT; i++) { spotId(kPhase4Cells[i].lat, kPhase4Cells[i].lon, id, sizeof id); for (const std::string& q : ids) CHECK(q != id); ids.push_back(id); }
}
// ---------------------------------------------------------------- the recommended spot
static bool atSea(const SpotView& v) { return chartCovers(v.lat, v.lon) && !chartIsLand(v.lat, v.lon); }
static double kmTo(const SpotView& v) { return NavMath::haversineDistanceMeters(s.lat, s.lon, v.lat, v.lon) / 1000; }
// The score written out again, over every cell, to compare with what the plotter picked.
static double scoreOf(int i) {
  SpotView v;
  if (!spotAt(i, v) || !v.cell || !atSea(v) || gMarineStore.cells[i].tier < 1) return 0;
  double top = 0; for (int k = 0; k < gMarineStore.cellCount; k++) top = fmax(top, gMarineStore.cells[k].probTenths);
  const double km = kmTo(v); if (km > 60) return 0;
  const double a = 0.3 / km, b = 1 - 1.5 / km;
  const GeoPt p = { s.lat + (v.lat - s.lat) * a, s.lon + (v.lon - s.lon) * a }, q = { s.lat + (v.lat - s.lat) * b, s.lon + (v.lon - s.lon) * b };
  return v.prob / top / (1 + km / 25) * (b > a && chartLandHit(p, q) >= 0 ? 0.5 : 1);
}
static int bestByHand() { int b = -1; double m = 0; for (int i = 0; i < gMarineStore.cellCount; i++) { const double v = scoreOf(i); if (v > m) { m = v; b = i; } } return b; }
static void fresh(double la = LA, double lo = LO) { bootSpots(ED, la, lo); syncSpots(s.epoch - 600, false); s.step(5000); gSafetyGate.acknowledgeAll(); s.step(600); s.ui.show(V_CHART); }
static void go() { press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 1000); }  // a hold when land is in the way
static void tRecommend() {
  RankWeights w; NEAR(rankScore(w, 1, 0), 1, 1e-6); NEAR(rankScore(w, 0.5f, 25), 0.25, 1e-6); CHECK(rankScore(w, 1, 61) == 0); CHECK(rankScore(w, 0, 5) == 0); CHECK(rankScore(w, 1, NAN) == 0);
  w.nearness = 0; CHECK(rankScore(w, 0.5f, 50) == 0.5f);  // a weight of 0 switches that part off
  // 1. several spots: the pick is the best balance, and not simply the closest
  int notNearest = 0, places = 0;
  static const double from[][2] = { { LA, LO }, { 18.90, 72.75 }, { 18.2, 72.7 }, { 17.6, 72.9 }, { 17.0, 73.1 }, { 16.4, 73.2 }, { 16.0, 73.3 }, { 19.6, 72.4 } };
  for (auto& f : from) {
    fresh(f[0], f[1]); const int r = s.ui.recommended(); CHECK(s.ui.recommendState() == RS_OK); CHECK(r == bestByHand()); if (r < 0) continue;
    SpotView v; spotAt(r, v); int near = -1; double m = 1e9; for (int i = 0; i < gMarineStore.cellCount; i++) { SpotView q; spotAt(i, q); if (atSea(q) && kmTo(q) < m) { m = kmTo(q); near = i; } }
    places++; notNearest += near != r; char id[16]; spotId(v.lat, v.lon, id, sizeof id); printf("  from %.2f %.2f: %s, %.1f %%, %.0f km (closest is %.0f km)\n", f[0], f[1], id, v.prob / 10.0, kmTo(v), m);
    look(); char b[32]; CHECK(shows("Best nearby")); CHECK(shows(id)); snprintf(b, sizeof b, "%.1f%%", v.prob / 10.0); CHECK(shows(b)); CHECK(shows("Within limit")); CHECK(shows("10 min")); CHECK(!shows("STALE"));
    snprintf(b, sizeof b, "%03d", (int)lround(NavMath::computeTrueBearingDeg(s.lat, s.lon, v.lat, v.lon)) % 360); CHECK(shows(b));
    s.ui.setZoom(7); look(); int stars = 0, all = 0; for (int k = 0; k < s.ui.marks(); k++) { stars += s.ui.mark(k).rec; all += s.ui.mark(k).n; CHECK(!s.ui.mark(k).sel); } CHECK(stars == 1); CHECK(all > 10);  // the others are still there
  }
  CHECK(places == 8); CHECK(notNearest > 0);
  // ranked when something changes, not on every frame
  fresh(); s.step(61000); uint32_t n = s.ui.rankings(); for (int i = 0; i < 40; i++) { s.step(500); look(); } CHECK(s.ui.rankings() <= n + 1);
  // 8. the boat moves: the pick follows
  const int r0 = s.ui.recommended(); s.lat = 16.4; s.lon = 73.2; s.step(3000); CHECK(s.ui.recommended() != r0); CHECK(s.ui.recommended() == bestByHand());
  // 2. only one spot
  fresh(); { const RuntimePhase4Cell c = gMarineStore.cells[s.ui.recommended()]; gMarineStore.cells[0] = c; gMarineStore.cellCount = 1; s.ui.spotsChanged(false); s.step(600); CHECK(s.ui.recommended() == 0); }
  // 3. none that qualifies, then none at all
  gMarineStore.cells[0].tier = 0; gMarineStore.namedCount = 0; s.ui.spotsChanged(false); s.step(5000); CHECK(s.ui.recommendState() == RS_NONE); look(); CHECK(shows("No good spot nearby")); CHECK(!shows("Best nearby")); CHECK(s.ui.recommended() < 0);
  gMarineStore.cellCount = 0; s.ui.spotsChanged(false); s.step(600); CHECK(s.ui.recommendState() == RS_EMPTY); look(); CHECK(shows("No fishing spots")); press(B_OK); CHECK(s.ui.view() == V_CHART_MENU); CHECK(!s.ui.route().active());
}
static void tRecNoGps() {
  fresh(); const int r = s.ui.recommended(); CHECK(r >= 0);
  s.compassFitted = false;  // so that any degree sign on the screen would be a bearing
  auto chart = [] { s.ui.show(V_CHART); gSafetyGate.acknowledgeAll(); s.step(600); look(); };
  s.gpsMode = GPS_LOST; s.step(8000); chart(); CHECK(s.ui.recommended() < 0); CHECK(s.ui.recommendState() == RS_NO_GPS); CHECK(shows("GPS LOST")); CHECK(shows("Nearest spot needs GPS")); CHECK(!shows("Best nearby")); CHECK(!shows("\xC2\xB0")); CHECK(s.ui.marks() > 3);
  // choosing by hand still works, without a distance, a bearing or a checked line
  press(B_OK); CHECK(s.ui.view() == V_SPOTS); look(); CHECK(shows("Needs a GPS position")); CHECK(!shows("\xC2\xB0")); press(B_DOWN); const SpotView v = chosen();
  press(B_OK); CHECK(s.ui.view() == V_CHECK); look(); CHECK(shows("line not checked")); CHECK(shows("--")); CHECK(!shows("\xC2\xB0")); CHECK(!shows("No land in the way"));
  press(B_UP); look(); CHECK(shows("Needs a GPS position")); press(B_PAGE);
  press(B_OK); CHECK(s.ui.route().active()); NEAR(s.ui.route().target().lat, v.lat, 1e-5); s.ui.show(V_STEER); look(); CHECK(shows("GPS LOST"));
  s.gpsMode = GPS_OK; s.step(3000); CHECK(s.ui.recommended() == r); CHECK(s.ui.recommendState() == RS_OK);  // ranking starts again
  // never had a position at all
  gSimStore.clear(); s.gpsMode = GPS_LOST; s.boot(ED, LA, LO); weather(1, 10); s.step(3000); syncSpots(s.epoch - 600, false); chart(); CHECK(shows("Searching for GPS")); CHECK(!shows("Best nearby")); CHECK(!shows("\xC2\xB0")); CHECK(s.ui.marks() > 3); s.gpsMode = GPS_OK;
}
static void tRecValid() {
  // 5. an expired prediction is never recommended, but stays on the map
  bootSpots(); s.ui.show(V_CHART); look(); CHECK(s.ui.recommendState() == RS_OLD); CHECK(s.ui.recommended() < 0); CHECK(shows("Prediction expired")); CHECK(!shows("Best nearby")); CHECK(s.ui.marks() > 3);
  // a valid INCOIS zone may be offered then: by distance only, and never with a score
  syncSpots(s.epoch - 30 * 86400, false, PFZ_SAMPLE_COUNT, s.epoch + 86400); s.step(5000); gSafetyGate.acknowledgeAll(); s.step(600); look();
  { SpotView v, q; CHECK(s.ui.recommended() >= ZONE_AT && spotAt(s.ui.recommended(), v)); CHECK(v.zone); CHECK(shows("Nearest official zone")); CHECK(shows(v.name)); CHECK(!shows("%"));
    press(B_OK); CHECK(s.ui.view() == V_CHECK); look(); CHECK(shows("No score")); CHECK(shows("Official advisory")); }
  syncSpots(s.epoch - 30 * 86400, false, PFZ_SAMPLE_COUNT, s.epoch - 60); CHECK(s.ui.recommendState() == RS_OLD);
  syncSpots(s.epoch - 600, true); CHECK(s.ui.recommendState() == RS_OLD);  // the model said its input was old
  syncSpots(s.epoch - 600, false, PFZ_SAMPLE_COUNT, s.epoch + 86400); { SpotView v; CHECK(s.ui.recommended() >= 0 && spotAt(s.ui.recommended(), v) && v.cell); }  // predictions come before zones
  // it runs out while the plotter is on
  fresh(); gMarineStore.meta.predictedAt -= 86400; const uint32_t end = predictionEnd(gMarineStore.meta.predictedAt); s.epoch = end - 90; s.step(62000); CHECK(s.ui.recommendState() == RS_OK); s.step(95000); CHECK(predictionOld(s.epoch)); CHECK(s.ui.recommendState() == RS_OLD);
  // 6. a new package counts at once; 7. a failed sync changes nothing
  fresh(); const int r = s.ui.recommended(); s.startSync(); s.step(1000); s.syncDone(false, "No answer"); s.step(2000); CHECK(s.ui.recommended() == r); CHECK(s.ui.recommendState() == RS_OK);
  { int other = -1; double m = 1e9; for (int i = 0; i < gMarineStore.cellCount; i++) { SpotView v; spotAt(i, v); if (i != r && atSea(v) && kmTo(v) < m) { m = kmTo(v); other = i; } }
    gMarineStore.cells[other].probTenths = 900; gMarineStore.cells[other].tier = 3; syncSpots(s.epoch, false); CHECK(s.ui.recommended() == other); }
  powerCut(); s.step(6000); CHECK(s.ui.recommendState() == RS_OK);  // offline after a restart
  // unsafe seas, an official warning and protected areas are left out, with the reason
  fresh(); weather(3.0f, 12); s.step(1500); for (int i = 0; i < 4 && s.ui.view() == V_ALERT; i++) press(B_OK); CHECK(s.ui.recommendState() == RS_UNSAFE); CHECK(s.ui.recommended() < 0); s.ui.show(V_CHART); look(); CHECK(shows("Nothing recommended"));
  { MarineSettings m = s.ui.settings(); m.maxWaveM = 5; s.ui.setSettings(m); s.step(600); CHECK(s.ui.recommendState() == RS_OK); }  // the skipper's own limit decides
  { static WxPack p; makeSampleWeather(p, s.epoch, 1, 10); p.warn = WARN_SEVERE; p.warnUntil = s.epoch + 86400; p.crc = crc32(&p, offsetof(WxPack, crc)); gWx.load(&p, sizeof p); s.ui.weatherChanged(); s.step(1500); CHECK(s.ui.recommendState() == RS_UNSAFE); }
  fresh(); { const float la = 16.045f, lo = 73.46f; CHECK(gLimits.zoneAt(la, lo) >= 0); gMarineStore.cells[0].lat = la; gMarineStore.cells[0].lon = lo; gMarineStore.cells[0].probTenths = 1000; gMarineStore.cells[0].tier = 3; s.lat = la; s.lon = lo - 0.1; syncSpots(s.epoch, false); s.step(3000); CHECK(s.ui.recommended() != 0); }
  fresh(); gWx.clear(); s.ui.weatherChanged(); s.step(5000); gSafetyGate.acknowledgeAll(); s.step(600); look(); CHECK(s.ui.recommendState() == RS_OK); CHECK(shows("Not checked")); CHECK(!shows("Within limit"));  // unknown is said, not guessed
}
static void openDetails() { press(B_PAGE); for (int i = 0; i < 9 && s.ui.view() == V_EXP_MENU; i++) { look(); if (i == 3) press(B_OK); else press(B_DOWN); if (s.ui.view() == V_SPOT) return; } CHECK(!"details"); }
static void tQuickSelect() {
  // 9. two presses: select, go
  fresh(); SpotView v; const int r = s.ui.recommended(); CHECK(spotAt(r, v));
  press(B_OK); CHECK(s.ui.view() == V_CHECK); CHECK(!s.ui.route().active()); NEAR(s.ui.picked().lat, v.lat, 1e-5); look(); char b[16]; snprintf(b, sizeof b, "%.1f%%", v.prob / 10.0); CHECK(shows(b)); CHECK(shows("Bearing")); CHECK(shows("Within limit")); CHECK(shows("Prediction"));
  press(B_PAGE); CHECK(s.ui.view() == V_CHART); CHECK(!s.ui.route().active()); CHECK(s.ui.following());
  press(B_OK); go(); CHECK(s.ui.route().active()); CHECK(s.ui.view() == V_EXP); NEAR(s.ui.route().target().lat, v.lat, 1e-5); NEAR(s.ui.route().target().lon, v.lon, 1e-5);
  // 11. under way: the card shows the destination, and the chart rings it
  s.throttleKt = 8; s.autoSteer = true; s.step(600000); s.ui.show(V_CHART); s.ui.setZoom(7); look(); CHECK(!shows("Best nearby")); snprintf(b, sizeof b, "%d%%", s.ui.route().progress()); CHECK(shows(b)); CHECK(s.ui.route().progress() > 0);
  int ring = 0; for (int k = 0; k < s.ui.marks(); k++) if (s.ui.mark(k).sel) { ring++; CHECK(s.ui.mark(k).i == r); } CHECK(ring == 1);
  press(B_OK); CHECK(s.ui.view() == V_EXP); openDetails(); look(); CHECK(shows("STOP GOING THERE")); press(B_PAGE); CHECK(s.ui.view() == V_EXP_MENU); CHECK(s.ui.route().active());
  s.ui.show(V_EXP); openDetails(); press(B_OK); press(B_OK, 1000); CHECK(!s.ui.route().active()); CHECK(s.ui.view() == V_CHART); look(); CHECK(shows("Best nearby"));
  // land in the way still needs a hold
  fresh(18.95, 72.97); if (s.ui.recommended() >= 0) { press(B_OK); look(); if (shows("Land in the way")) { press(B_OK); CHECK(!s.ui.route().active()); press(B_OK, 1000); CHECK(s.ui.route().active()); printf("  land in the way: needs a hold\n"); } }
  // new data without this spot closes the question
  fresh(); press(B_OK); CHECK(s.ui.view() == V_CHECK); gMarineStore.cells[s.ui.recommended()].lat += 0.05f; syncSpots(s.epoch, false); CHECK(s.ui.view() == V_CHART);
}
static void tExplore() {
  // 10. from the question to the other spots
  fresh(); const int r = s.ui.recommended(); press(B_OK); press(B_DOWN); CHECK(s.ui.view() == V_SPOTS); CHECK(s.ui.spotChosen() != r); CHECK(s.ui.spotChosen() == s.ui.spotInOrder(s.ui.spotInOrder(0) == r ? 1 : 0));  // the closest other one
  press(B_DOWN); const SpotView v = chosen(); press(B_OK); CHECK(s.ui.view() == V_CHECK); NEAR(s.ui.picked().lat, v.lat, 1e-5); press(B_PAGE); CHECK(s.ui.view() == V_SPOTS); NEAR(chosen().lat, v.lat, 1e-5);
  press(B_PAGE); CHECK(s.ui.view() == V_CHART); CHECK(s.ui.recommended() == r); CHECK(s.ui.following()); look(); CHECK(shows("Best nearby"));
  // the cross: hold OK changes N-S, E-W, spot to spot
  press(B_OK); press(B_DOWN); const int c = s.ui.spotChosen(); press(B_OK, 1000); CHECK(s.ui.view() == V_PAN); CHECK(s.ui.spotChosen() == c); look(); CHECK(shows("move left and right")); CHECK(shows("Select"));
  for (int i = 0; i < 12 && s.ui.spotChosen() >= 0; i++) press(B_UP);
  CHECK(s.ui.spotChosen() < 0); look(); CHECK(shows("Map point")); press(B_OK); CHECK(s.ui.view() == V_ACT); press(B_PAGE); CHECK(s.ui.view() == V_PAN);  // any other point can be gone to as before
  press(B_OK, 1000); look(); CHECK(s.ui.view() == V_PAN); CHECK(shows("spot to spot")); CHECK(shows("W")); press(B_OK, 1000); CHECK(s.ui.view() == V_SPOTS); CHECK(s.ui.spotChosen() >= 0);
  press(B_PAGE); CHECK(s.ui.view() == V_CHART); CHECK(s.ui.following());
  // steer the cross to a spot and take it
  press(B_OK, 1000); press(B_OK); CHECK(s.ui.view() == V_PAN); s.ui.setZoom(6);
  { SpotView q = {}; for (int i = 0; i < gMarineStore.cellCount; i++) { spotAt(i, q); if (atSea(q) && q.lat > s.lat + 0.3 && fabs(q.lon - s.lon) > 0.1 && fabs(q.lon - s.lon) < 0.6) break; }
    const double px = 24 / (kZoom[6] * 110.57); for (int i = 0; i < (int)lround((q.lat - s.lat) / px); i++) press(B_UP);
    press(B_OK, 1000); const double e = (q.lon - s.lon) * 105.6 * kZoom[6] / 24; for (int i = 0; i < (int)lround(fabs(e)); i++) press(e > 0 ? B_DOWN : B_UP);
    CHECK(s.ui.spotChosen() >= 0); if (s.ui.spotChosen() >= 0) NEAR(chosen().lat, q.lat, 1e-5);
    press(B_OK); CHECK(s.ui.view() == V_CHECK); press(B_PAGE); CHECK(s.ui.view() == V_PAN); press(B_OK); go(); CHECK(s.ui.route().active()); NEAR(s.ui.route().target().lat, q.lat, 1e-5); NEAR(s.ui.route().target().lon, q.lon, 1e-5); }
  // round and round never loses the way back
  fresh(); press(B_OK); for (int i = 0; i < 20; i++) { press(B_UP); press(B_OK); press(B_DOWN); press(B_OK); } for (int i = 0; i < 8 && s.ui.view() != V_CHART; i++) press(B_PAGE); CHECK(s.ui.view() == V_CHART); CHECK(s.ui.following()); CHECK(!s.ui.route().active());
}
// Power on with stored weather and a GPS that gives no time: the values are shown with the hour they
// belong to, and nothing treats them as current.
static void tWeatherNoClock() {
  boot(); weather(3.0f, 30); s.write("wx", &gWx.pack(), sizeof(WxPack));
  const uint32_t at = gWx.pack().generated; Weather w = gWx; float f; char b[32];
  s.gpsMode = GPS_LOST; powerCut(); s.gpsMode = GPS_LOST; s.step(6000);
  CHECK(s.ui.epoch() == 0); CHECK(gWx.has());
  for (int i = 0; i < gSafetyGate.activeCount(); i++) { const uint8_t k = gSafetyGate.activeAt(i)->code; CHECK(k != SGC_HIGH_WAVE && k != SGC_HIGH_WIND && k != SGC_SEA_BUILDING); }
  gSafetyGate.acknowledgeAll(); s.step(600);
  s.ui.show(V_WX); look(); CHECK(w.at(WX_AIR, at, f)); snprintf(b, sizeof b, "%.0f", f); CHECK(shows(b)); CHECK(shows("3.")); CHECK(shows("No clock")); CHECK(!shows("N/A")); CHECK(!shows("Forecast")); CHECK(shows("Can't check") || !shows("No official warning"));
  for (int g = 0; g < 6; g++) for (int m = 0; m < 3; m++) { s.ui.show(V_WX_DETAIL); s.ui.setWxPage(g, m); look(); CHECK(shows("No clock")); CHECK(!shows("Within limit")); CHECK(!shows("Above limit")); CHECK(!shows("High tide") && !shows("Low tide")); }
  s.ui.setClock(s.epoch); s.ui.show(V_WX); look(); CHECK(!shows("No clock")); CHECK(shows("Forecast"));  // a sync or GPS time brings the normal page back
}
static void tWifi() {
  WifiList l; char u[96];
  CHECK(l.good()); CHECK(!l.add("", "12345678")); CHECK(!l.add("a", "short")); CHECK(!l.add("123456789012345678901234567890123", "")); CHECK(l.n == 0);
  CHECK(l.add("Home", "password1")); CHECK(l.add("Open", "")); CHECK(l.n == 2 && !strcmp(l.net[0].ssid, "Open"));
  CHECK(l.add("Home", "password2")); CHECK(l.n == 2 && l.find("Home") == 0 && !strcmp(l.net[0].pass, "password2"));
  CHECK(l.add("C", "12345678") && l.add("D", "12345678") && l.add("E", "12345678")); CHECK(l.n == 5);
  CHECK(l.add("F", "12345678")); CHECK(l.n == 5 && l.find("Open") < 0 && l.find("Home") == 4); CHECK(l.good());
  const int rssi[5] = { 0, -80, 0, -50, -60 }; uint8_t o[5];  // F E D C Home
  CHECK(l.order(rssi, o) == 5); CHECK(o[0] == 3 && o[1] == 4 && o[2] == 1 && o[3] == 0 && o[4] == 2);
  l.remove(4); l.remove(0); l.remove(9); CHECK(l.n == 3 && l.find("F") < 0 && l.good());
  WifiList bad; bad.n = 9; CHECK(!bad.good()); bad.n = 1; CHECK(!bad.good());
  const char* site = "https://matsya-ai.onrender.com/api/v1/marine_bundle";
  for (const char* in : { "matsya-ai.onrender.com", " https://matsya-ai.onrender.com/ ", "https://matsya-ai.onrender.com/api/v1/marine_bundle", "matsya-ai.onrender.com/api/v1/health" })
    { CHECK(serverUrl(in, u, sizeof u)); CHECK(!strcmp(u, site)); }
  CHECK(serverUrl("http://192.168.0.5:8000", u, sizeof u)); CHECK(!strcmp(u, "http://192.168.0.5:8000/api/v1/marine_bundle"));
  for (const char* in : { "", "  ", "https://", "https", "localhost", "a b.com", "user:pw@site.com", "site.com?x=1", "javascript:alert(1)<", "site.com:80x", ".com" }) CHECK(!serverUrl(in, u, sizeof u));
  CHECK(!serverUrl("a-very-long-name-a-very-long-name-a-very-long-name-a-very-long-name-a-very-long.example.com", u, sizeof u));
  // the screen: Up on the sync page opens it, Back leaves it
  boot(); s.wifi = WifiSetup(); s.ui.show(V_SYNC); press(B_UP); CHECK(s.ui.view() == V_WIFI); CHECK(s.wifi.active); look(); CHECK(shows("40718265")); CHECK(shows("192.168.4.1")); CHECK(shows("Matsya-A1B2"));
  press(B_UP); press(B_OK); CHECK(s.ui.view() == V_WIFI); press(B_PAGE); CHECK(s.ui.view() != V_WIFI);
  s.ui.wifiSaved("Harbour", "12345678", site); CHECK(!strcmp(s.ui.settings().wifiSsid, "Harbour")); CHECK(!strcmp(s.ui.settings().syncUrl, site));
  powerCut(); s.step(500); CHECK(!strcmp(s.ui.settings().syncUrl, site));
  s.ui.show(V_SYNC); s.startSync(); s.step(200); press(B_UP); CHECK(s.ui.view() == V_SYNC);  // not during a sync
}
static void tSpotDetails() {
  bootSpots(); syncSpots(s.epoch - 3600, false);
  press(B_OK); CHECK(s.ui.view() == V_CHECK); press(B_UP); CHECK(s.ui.view() == V_SPOT);
  const SpotView v = chosen(); char b[32];
  look(); snprintf(b, sizeof b, "%.1f%%", v.prob / 10.0); CHECK(shows(b)); snprintf(b, sizeof b, "%d / 100", v.hab); CHECK(shows(b)); snprintf(b, sizeof b, "%.3f", v.lat); CHECK(shows(b));
  press(B_DOWN); look(); CHECK(shows("Confidence")); CHECK(shows("Species")); CHECK(shows("N/A")); CHECK(shows("min")); CHECK(!shows("STALE")); CHECK(shows("just now"));
  // water and weather come from the forecast point nearest the spot
  Weather w = gWx; w.setPlace(v.lat, v.lon); float f;
  press(B_DOWN); look(); CHECK(w.at(WX_SST, s.epoch, f)); snprintf(b, sizeof b, "%.1f", f); CHECK(shows(b)); CHECK(shows("Measured water")); CHECK(shows("N/A")); CHECK(shows(w.pack().d[w.district()].name));
  int lo, hi; CHECK(chartDepthBand(v.lat, v.lon, lo, hi)); snprintf(b, sizeof b, "%d", lo); CHECK(shows(b));
  press(B_DOWN); look(); CHECK(w.at(WX_GUST, s.epoch, f)); snprintf(b, sizeof b, "%.0f kt", f); CHECK(shows(b)); CHECK(w.at(WX_WAVE, s.epoch, f)); snprintf(b, sizeof b, "%.1f m", f); CHECK(shows(b)); CHECK(shows("None"));
  gWx.clear(); s.step(600); look(); CHECK(shows("N/A")); CHECK(shows("Not checked")); CHECK(!shows(" kt")); CHECK(shows("Never"));
}
static void tSpotGo() {
  bootSpots(); s.throttleKt = 6; gMarineFeatures.addWaypoint(18.5, 72.6, 0, "WPT", false);
  press(B_OK); const SpotView v = chosen();
  press(B_OK); CHECK(s.ui.view() == V_CHECK); CHECK(!s.ui.route().active());  // asks first
  press(B_PAGE); CHECK(s.ui.view() == V_SPOTS); CHECK(!s.ui.route().active());
  press(B_OK); press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 1000);
  CHECK(s.ui.route().active()); CHECK(s.ui.view() == V_EXP); CHECK(s.ui.route().target().kind == PK_FISH);
  NEAR(s.ui.route().target().lat, v.lat, 1e-5); NEAR(s.ui.route().target().lon, v.lon, 1e-5);
  CHECK(gMarineFeatures.waypointAt(0) != nullptr); NEAR(gMarineFeatures.waypointAt(0)->lat, 18.5, 1e-4); CHECK(gMarineFeatures.waypointAt(1) == nullptr);  // marks are untouched
  s.autoSteer = true; s.step(60000); look(); CHECK(shows("To go")); CHECK(shows("Arrive")); CHECK(shows("Bearing")); CHECK(shows("SOG"));
  const float m = s.ui.route().totalM(); s.step(120000); CHECK(s.ui.route().totalM() < m - 200); CHECK(s.ui.route().progress() > 0);
  NEAR(s.ui.route().bearing(), NavMath::computeTrueBearingDeg(s.lat, s.lon, v.lat, v.lon), 1);
  // the magenta line starts towards the spot
  s.ui.show(V_CHART); s.ui.setZoom(4); look();
  { const double q = s.ui.route().bearing() * 0.01745329; int pink = 0; const Color r = theme(TH_DAY).route;
    for (int d = 22; d < 60; d++) { const int x = (int)lround(120 + d * sin(q)), y = (int)lround((CARD_Y + 50) / 2 - d * cos(q)); if (x > 5 && x < 200 && y > 60 && y < CARD_Y) pink += px[y * SCR_W + x] == r; } CHECK(pink > 10); }
  // a new prediction does not change where we are going
  syncSpots(s.epoch, false); CHECK(s.ui.route().active()); NEAR(s.ui.route().target().lat, v.lat, 1e-5);
  // stopping needs a hold
  press(B_OK); CHECK(s.ui.view() == V_EXP); openDetails(); look(); CHECK(shows("STOP GOING THERE")); press(B_OK); CHECK(s.ui.view() == V_CONFIRM); press(B_OK); CHECK(s.ui.route().active()); press(B_OK, 1000); CHECK(!s.ui.route().active()); CHECK(s.ui.view() == V_CHART);
}
static void tSpotFilters() {
  bootSpots(); const int all = s.ui.spotsShown();
  int n[SL_COUNT] = {};
  for (int i = 0; i < PHASE4_CELL_COUNT; i++) { SpotView v; spotAt(i, v); if (chartCovers(v.lat, v.lon) && !chartIsLand(v.lat, v.lon)) n[v.level]++; }
  CHECK(n[SL_HIGH] && n[SL_MED] && n[SL_LOW]); CHECK(n[SL_HIGH] + n[SL_MED] + n[SL_LOW] == all);
  auto row = [](int r) { s.ui.show(V_SPOTSET); for (int i = 0; i < r; i++) press(B_DOWN); press(B_OK); };
  row(2); CHECK(s.ui.spotsShown() == all - n[SL_MED]); row(3); CHECK(s.ui.spotsShown() == n[SL_HIGH]);
  s.ui.show(V_CHART); press(B_OK); for (int i = 0; i < s.ui.spotsInOrder(); i++) { CHECK(chosen().level == SL_HIGH); press(B_DOWN); } press(B_PAGE);
  row(8); CHECK(s.ui.settings().spotByScore); s.ui.show(V_CHART); press(B_OK); int last = 1001; for (int i = 0; i < s.ui.spotsInOrder(); i++) { SpotView v; spotAt(s.ui.spotInOrder(i), v); CHECK(v.prob <= last); last = v.prob; }
  press(B_DOWN); press(B_OK); press(B_UP); CHECK(s.ui.view() == V_SPOT); const int c = s.ui.spotChosen(); press(B_PAGE); press(B_PAGE);
  row(7); look(); CHECK(s.ui.settings().spotScores);
  powerCut(); s.step(5000);  // filters and the chosen spot come back
  CHECK(s.ui.spotsShown() == n[SL_HIGH]); CHECK(s.ui.settings().spotByScore && s.ui.settings().spotScores); CHECK(s.ui.spotChosen() == c);
  press(B_OK); CHECK(s.ui.spotsShown() == n[SL_HIGH]);  // the first OK only answers the "No weather data" strip
  for (int i = 0; i < 4 && s.ui.view() == V_ALERT; i++) press(B_OK);
  row(1); CHECK(s.ui.spotsShown() == 0); s.ui.show(V_CHART); look(); CHECK(s.ui.marks() == 0); press(B_OK); look(); CHECK(shows("No fishing spots"));
  row(5); CHECK(s.ui.spotsShown() == all); row(0); CHECK(s.ui.spotsShown() == 0); row(0); CHECK(s.ui.spotsShown() == all);
}
static void tSpotAge() {
  // valid to the end of the next local day, never without a clock, never when the model used old input
  const uint32_t at = 1795600800;  // 2026-11-25 15:30 IST
  gMarineStore.meta = SpotMeta(); gMarineStore.meta.predictedAt = at;
  CHECK(!predictionOld(at + 60)); CHECK(!predictionOld(predictionEnd(at) - 1)); CHECK(predictionOld(predictionEnd(at))); NEAR((predictionEnd(at) - at) / 3600.0, 32.5, 0.01); CHECK(predictionOld(0));
  gMarineStore.meta.inputsStale = true; CHECK(predictionOld(at + 60)); CHECK(zonesOld(at));
  bootSpots(); s.ui.show(V_CHART); look(); CHECK(shows("Prediction")); CHECK(shows("24 ")); CHECK(shows("ago")); for (int k = 0; k < s.ui.marks(); k++) CHECK(s.ui.mark(k).old);
  // fresh after a sync, zones included; all of it still there after a power cut without any network
  syncSpots(s.epoch - 600, false, PFZ_SAMPLE_COUNT, s.epoch + 86400); const int n = s.ui.spotsShown(); look(); for (int k = 0; k < s.ui.marks(); k++) CHECK(!s.ui.mark(k).old); CHECK(shows("Fishing spots updated"));
  powerCut(); s.step(5000); CHECK(s.ui.spotsShown() == n); CHECK(gMarineStore.meta.synced); CHECK(gMarineStore.pfzCount == PFZ_SAMPLE_COUNT); s.ui.show(V_CHART); look(); for (int k = 0; k < s.ui.marks(); k++) CHECK(!s.ui.mark(k).old);
  s.epoch += 4 * 86400;  // the same copy four days later is marked old
  powerCut(); s.step(5000); for (int i = 0; i < 4 && s.ui.view() == V_ALERT; i++) press(B_OK); s.ui.show(V_CHART); look(); CHECK(s.ui.marks() > 0); for (int k = 0; k < s.ui.marks(); k++) CHECK(s.ui.mark(k).old); CHECK(shows("4 d"));
  // zones: named, no score
  for (int i = 0; i < SPOT_MAX; i++) { SpotView v; if (spotAt(i, v) && v.zone && chartCovers(v.lat, v.lon) && !chartIsLand(v.lat, v.lon)) { s.ui.show(V_SPOT); s.ui.chooseSpot(i); look(); CHECK(shows(v.name)); CHECK(shows("N/A")); CHECK(!shows("%")); break; } }
  // a damaged file is refused and the built-in spots are used
  gSimStore["marine"][900] ^= 1; powerCut(); s.step(5000); CHECK(!gMarineStore.meta.synced); CHECK(gMarineStore.pfzCount == 0); CHECK(s.ui.spotsShown() > 70);
  // the built-in INCOIS examples are never shown as real
  bootSpots(); CHECK(gMarineStore.pfzCount == 0);
  // a spot that a new prediction no longer has closes its panel
  press(B_OK); press(B_OK); press(B_UP); CHECK(s.ui.view() == V_SPOT); const int i = s.ui.spotChosen(); gMarineStore.cells[i].lat += 0.05f; syncSpots(s.epoch, false); CHECK(s.ui.view() == V_CHART); CHECK(s.ui.spotChosen() < 0); CHECK(s.ui.following());
}
static void tSpotJson() {
#ifdef HAVE_JSON
  using namespace spotbundle;
  CHECK(isoEpoch("2026-11-25T21:37:48.687168+00:00") == PHASE4_PREDICTED_AT); CHECK(isoEpoch("2026-11-26T03:07:48+05:30") == PHASE4_PREDICTED_AT); CHECK(isoEpoch("2026-11-25T21:37:48Z") == PHASE4_PREDICTED_AT);
  CHECK(isoEpoch("UNAVAILABLE") == 0); CHECK(isoEpoch("") == 0); CHECK(isoEpoch(nullptr) == 0);
  static RuntimePhase4Cell c[MAX_RUNTIME_CELLS]; static RuntimePfzPoint z[MAX_RUNTIME_PFZ];
  JsonDocument d;
  CHECK(!deserializeJson(d, "{\"provenance\":{\"prediction_timestamp\":\"2026-12-19T01:00:00+00:00\",\"prediction_freshness\":\"LIVE\",\"pfz_valid_until\":null},"
    "\"cells\":[{\"lat\":17.375,\"lon\":72.375,\"prob_tenths\":282,\"hab_pct\":null,\"tier\":3},{\"lat\":50,\"lon\":72,\"prob_tenths\":900},{\"lat\":16.375,\"lon\":72.875,\"prob_tenths\":9999,\"hab_pct\":73,\"tier\":2}],"
    "\"pfz\":[{\"name\":\"A very long landing centre name here\",\"lat\":18.7,\"lon\":72.6}]}"));
  CHECK(parseCells(d, c) == 2); CHECK(c[0].habPct == HAB_UNKNOWN); CHECK(c[0].probTenths == 282 && c[1].probTenths == 1000 && c[1].habPct == 73);
  static RuntimeNamedSpot q[MAX_NAMED_SPOTS]; CHECK(parseNamed(d, q) == 0);
  { JsonDocument e; CHECK(!deserializeJson(e, "{\"cells\":[{\"lat\":17.375,\"lon\":72.375,\"tier\":3}],\"spots\":[{\"id\":\"C01\",\"name\":\"Cell #1\",\"lat\":17.375,\"lon\":72.375,\"confidence_pct\":28,\"depth_m\":0},{\"id\":\"X\",\"lat\":0,\"lon\":0}]}"));
    CHECK(parseCells(e, c) == 0);  // no probability is not 0 %
    CHECK(parseNamed(e, q) == 1); CHECK(!strcmp(q[0].id, "C01") && q[0].confidencePct == 28 && q[0].depthM == 0); CHECK(parseMeta(e).cellsSent == 1); parseCells(d, c); }
  CHECK(parseZones(d, z) == 1); CHECK(strlen(z[0].name) == 25); SpotMeta m = parseMeta(d); CHECK(m.predictedAt == isoEpoch("2026-12-19T01:00:00Z")); CHECK(!m.inputsStale && m.pfzUntil == 0 && m.synced);
  if (!gBundleFile) return;
  std::ifstream f(gBundleFile); std::stringstream ss; ss << f.rdbuf(); CHECK(!deserializeJson(d, ss.str()));
  const int n = parseCells(d, c), k = parseZones(d, z); m = parseMeta(d); CHECK(n == 97); CHECK(m.predictedAt == PHASE4_PREDICTED_AT); CHECK(m.inputsStale); CHECK(k == m.zonesSent && n == m.cellsSent); CHECK(parseNamed(d, q) == 6); CHECK(m.generatedAt > 0); CHECK(m.mode[0] && m.model[0]); CHECK(!strcmp(m.schema, "2.0")); CHECK(m.chlAt > 1790000000u);
  int chl = 0; for (int i = 0; i < n; i++) chl += c[i].chlX100 != CHL_UNKNOWN; CHECK(chl > 50); printf("  chlorophyll for %d of %d cells\n", chl, n);
  bool same = true; for (int i = 0; i < n; i++) { bool hit = false; for (int j = 0; j < PHASE4_CELL_COUNT; j++) hit |= c[i].lat == kPhase4Cells[j].lat && c[i].lon == kPhase4Cells[j].lon && c[i].tier == kPhase4Cells[j].tier && c[i].habPct == kPhase4Cells[j].habPct; same &= hit; } CHECK(same);
  printf("  server bundle: %d cells, %d zones, zones valid until %u\n", n, k, (unsigned)m.pfzUntil);
#else
  printf("  skipped: run 'pio run -e esp32_matsya' once to fetch ArduinoJson\n");
#endif
}
// ---------------------------------------------------------------- flash storage
// Looks like LittleFS. Power fails after `fuse` written bytes or file operations; `badByte` is a worn-out cell.
struct FakeFs {
  std::map<std::string, std::string> d;
  int fuse = 1 << 30;
  size_t total = 896 * 1024;
  bool badByte = false;
  struct F {
    FakeFs* fs; std::string name; bool good; size_t at;
    explicit operator bool() const { return good; }
    size_t size() const { return fs->d[name].size(); }
    size_t write(const uint8_t* p, size_t n) { size_t k = 0; for (; k < n && fs->fuse > 0; k++, fs->fuse--) fs->d[name].push_back((char)(p[k] ^ (fs->badByte && k == 50))); return k; }
    int read(uint8_t* p, size_t n) { const std::string& v = fs->d[name]; size_t k = 0; while (k < n && at < v.size()) p[k++] = (uint8_t)v[at++]; return (int)k; }
    void close() {}
  };
  bool exists(const char* p) { return d.count(p) > 0; }
  bool remove(const char* p) { return fuse > 0 && d.erase(p) > 0; }
  bool rename(const char* a, const char* b) { if (fuse-- <= 0 || !exists(a)) return false; d[b] = d[a]; d.erase(a); return true; }
  F open(const char* p, const char* m) { F f = { this, p, true, 0 }; if (*m == 'w') { if (fuse <= 0) f.good = false; else d[p].clear(); } else f.good = exists(p); return f; }
  size_t totalBytes() { return total; }
  size_t usedBytes() { size_t n = 8192; for (auto& q : d) n += (q.second.size() + 4095) / 4096 * 4096; return n; }
};
static void tFlashStore() {
  const std::string a(300, 'a'), b(700, 'b');
  FakeFs fs;
  CHECK(storeWrite(fs, "/marine", a.data(), a.size()) == STORE_OK); CHECK(fs.d["/marine"] == a); CHECK(fs.d.size() == 1);
  CHECK(storeWrite(fs, "/marine", b.data(), b.size()) == STORE_OK); CHECK(fs.d["/marine"] == b);
  // a power cut at any moment leaves the whole old file or the whole new one, and the next save works
  for (int cut = 0; cut <= 702; cut++) {
    FakeFs p; storeWrite(p, "/marine", a.data(), a.size()); p.fuse = cut;
    const StoreResult r = storeWrite(p, "/marine", b.data(), b.size());
    CHECK(p.d["/marine"] == (r == STORE_OK ? b : a)); CHECK((r == STORE_OK) == (cut >= 701));
    p.fuse = 1 << 30; CHECK(storeWrite(p, "/marine", b.data(), b.size()) == STORE_OK); CHECK(p.d["/marine"] == b); CHECK(p.d.size() == 1);
  }
  fs.badByte = true; CHECK(storeWrite(fs, "/marine", a.data(), a.size()) == STORE_FAILED); CHECK(fs.d["/marine"] == b);
  fs.badByte = false; fs.total = 20000; CHECK(storeWrite(fs, "/marine", a.data(), a.size()) == STORE_FULL); CHECK(fs.d["/marine"] == b);
}
// ---------------------------------------------------------------- the whole marine package
static void tColours() {
  bootSpots(); MarineSettings m = s.ui.settings(); m.theme = TH_AUTO; s.ui.setSettings(m);
  uint32_t rise, set; sunTimes(s.lat, s.lon, s.epoch, rise, set);
  auto back = [&](uint32_t e) { bootSpots(e); m = s.ui.settings(); m.theme = TH_AUTO; s.ui.setSettings(m); s.step(2000); for (int i = 0; i < 4 && s.ui.view() == V_ALERT; i++) press(B_OK); s.ui.show(V_OPTIONS); look(); CHECK(shows("Auto")); return px[200 * SCR_W + 1]; };
  CHECK(back(rise - 1200) == theme(TH_NIGHT).bg); CHECK(back(rise + 1200) == theme(TH_DAY).bg); CHECK(back(set - 1200) == theme(TH_DAY).bg); CHECK(back(set + 1200) == theme(TH_NIGHT).bg);
  // the key goes through all four, and the choice is kept
  s.ui.show(V_OPTIONS); for (const char* w : { "Day", "Night", "Red", "Auto" }) { press(B_OK); look(); CHECK(shows(w)); }
  powerCut(); CHECK(s.ui.settings().theme == TH_AUTO);
}
static void tChlorophyll() {
  bootSpots(); s.ui.show(V_SPOT); s.ui.chooseSpot(0); s.ui.setSpotPage(2); look(); CHECK(shows("Chlorophyll")); CHECK(!shows("mg/m3"));
  gMarineStore.cells[0].chlX100 = 83; gMarineStore.meta.chlAt = 1792065600; look(); CHECK(shows("0.83 mg/m3, 15 Oct"));
  gMarineStore.cells[0].chlX100 = 1000; look(); CHECK(shows(">10 mg/m3"));
  s.lat = gMarineStore.cells[0].lat + 0.05; s.lon = gMarineStore.cells[0].lon; s.step(2000); s.ui.show(V_WX); s.ui.setWxPage(G_SKY, 0); s.ui.show(V_WX_DETAIL); s.ui.setWxPage(G_SKY, 0); look(); CHECK(shows(">10 mg/m3")); CHECK(shows("Satellite 15 Oct"));
}
static void tPackage() {
  bootSpots(); syncSpots(s.epoch - 600, false, PFZ_SAMPLE_COUNT, s.epoch + 86400);
  gMarineStore.cells[3].consistencyYears = 4; gMarineStore.conditions.waveHeightM = 1.25f; strcpy(gMarineStore.conditions.safetyStatus, "NO_WARN_DATA");
  // as many INCOIS zones as a real advisory has
  while (gMarineStore.pfzCount < 110) { RuntimePfzPoint& p = gMarineStore.pfzPoints[gMarineStore.pfzCount]; snprintf(p.name, sizeof p.name, "Z%d", gMarineStore.pfzCount); p.lat = 16 + gMarineStore.pfzCount * 0.03f; p.lon = 72.2f; gMarineStore.pfzCount++; }
  gMarineStore.meta.zonesSent = 110; s.ui.spotsChanged(true); s.step(200);
  static MarineRuntimeStore was; was = gMarineStore;
  const int n = s.ui.spotsShown(); CHECK(n > 84 + 60);
  powerCut(); s.step(5000);  // no network: every value is back exactly
  CHECK(gMarineStore.cellCount == 97 && gMarineStore.pfzCount == 110 && gMarineStore.namedCount == 2); CHECK(s.ui.spotsShown() == n);
  for (int i = 0; i < 97; i++) { const RuntimePhase4Cell &a = was.cells[i], &b = gMarineStore.cells[i]; CHECK(a.lat == b.lat && a.lon == b.lon && a.probTenths == b.probTenths && a.habPct == b.habPct && a.tier == b.tier && a.distKmX10 == b.distKmX10 && a.consistencyYears == b.consistencyYears); }
  for (int i = 0; i < 110; i++) CHECK(!strcmp(was.pfzPoints[i].name, gMarineStore.pfzPoints[i].name) && was.pfzPoints[i].lat == gMarineStore.pfzPoints[i].lat && was.pfzPoints[i].lon == gMarineStore.pfzPoints[i].lon);
  CHECK(!strcmp(gMarineStore.named[1].name, "Angria Bank west") && gMarineStore.named[1].depthM == 22); CHECK(gMarineStore.conditions.waveHeightM == 1.25f); CHECK(!strcmp(gMarineStore.meta.model, "Phase4_SpatioOcean_v1"));
  // the sync page says what is stored
  s.ui.show(V_SYNC); look(); CHECK(shows("97")); CHECK(shows("110")); CHECK(shows("KB")); CHECK(shows("Up to date")); CHECK(shows("Valid until"));
  // every one of the 97 squares is drawn where it belongs, on the sea and never over land: compare the map with and without them
  static Color with[SCR_W * SCR_H]; int drawn = 0, landRows = 0, onLand = 0, creek = 0;
  MarineSettings m = s.ui.settings(); m.spotMask = 7;
  for (int i = 0; i < 97; i++) {
    const RuntimePhase4Cell c = gMarineStore.cells[i];
    s.gpsMode = GPS_OK; s.lat = c.lat; s.lon = c.lon; s.step(1200); s.ui.show(V_CHART); s.ui.setZoom(5);  // 6 px/km: the square is 158 x 166 px round the boat
    m.spotGrid = true; s.ui.setSettings(m); look(); memcpy(with, px, sizeof px); m.spotGrid = false; s.ui.setSettings(m); look();
    auto diff = [&](int x, int y) { return with[y * SCR_W + x] != px[y * SCR_W + x]; };
    int side = 0, sea = 0;
    for (int y = 120; y < 216; y++) {  // left edge at 120 - 79
      const double la = c.lat - (y - (CARD_Y + 50) / 2.0) / (110.57 * kZoom[5]);
      int land = 0, seen = 0;
      for (int dx = -6; dx <= 6; dx += 2) for (int dy = -4; dy <= 4; dy += 4) land += chartIsLand(la + dy / (110.57 * kZoom[5]), c.lon - 0.125 + dx / (105.6 * kZoom[5]));
      for (int x = 38; x <= 45; x++) seen |= diff(x, y);
      if (land == 21) { landRows++; onLand += seen; } else if (!land) { sea++; side += seen; }
    }
    if (sea < 20) creek++;  // a few pixels of creek, mostly under the coast line
    else if (side * 96 >= sea * 80) drawn++; else printf("  square %d at %.3f %.3f: line on %d of %d sea rows\n", i, c.lat, c.lon, side, sea);
  }
  CHECK(drawn + creek == 97); CHECK(drawn >= 85); CHECK(landRows > 100); CHECK(onLand == 0); printf("  %d of 97 prediction squares drawn in the right place, %d with that edge on land, %d lines over land\n", drawn, creek, onLand);
  // a place that only the server names has its own marker; the copy of cell 1 does not double it
  bootSpots(); syncSpots(s.epoch - 600, false); SpotView v; CHECK(!spotAt(NAMED_AT, v)); CHECK(spotAt(NAMED_AT + 1, v)); CHECK(v.level == SL_NAMED && !v.cell && !v.zone);
  s.ui.show(V_SPOT); s.ui.chooseSpot(NAMED_AT + 1); s.ui.setSpotPage(4); look(); CHECK(shows("Angria Bank west")); CHECK(shows("W07")); CHECK(shows("22 m")); CHECK(!shows("%"));
  s.ui.chooseSpot(0); look(); CHECK(shows("C01")); CHECK(shows("Seasonal average")); CHECK(shows("Phase4")); CHECK(shows("104"));
  gMarineStore.cells[0].consistencyYears = 4; look(); CHECK(shows("4 / 5"));
  // going to an INCOIS zone and to a named place works like going to a cell, and survives a power cut
  syncSpots(s.epoch - 600, false, PFZ_SAMPLE_COUNT, s.epoch + 86400);
  for (int want : { ZONE_AT, NAMED_AT + 1 }) {
    gSafetyGate.acknowledgeAll(); s.step(1200);  // else the first OK only answers the alert strip
    while (want < SPOT_MAX && (!spotAt(want, v) || !chartCovers(v.lat, v.lon) || chartIsLand(v.lat, v.lon))) want++;
    s.ui.show(V_SPOT); s.ui.chooseSpot(want); press(B_OK); CHECK(s.ui.view() == V_CHECK); press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 1000);
    CHECK(s.ui.route().active()); NEAR(s.ui.route().target().lat, v.lat, 1e-5); NEAR(s.ui.route().target().lon, v.lon, 1e-5);
    powerCut(); s.step(5000); CHECK(s.ui.view() == V_RESUME); press(B_OK); CHECK(s.ui.route().active()); NEAR(s.ui.route().target().lat, v.lat, 1e-5); CHECK(s.ui.spotChosen() == want);
    s.gpsMode = GPS_LOST; s.step(12000); s.ui.show(V_STEER); look(); CHECK(shows("GPS")); CHECK(shows("--")); const float far = s.ui.route().totalM();
    s.lat += 0.02; s.step(3000); CHECK(s.ui.route().totalM() == far);  // no movement is made up
    s.gpsMode = GPS_OK; s.step(3000); CHECK(fabsf(s.ui.route().totalM() - far) > 100);
    spotAt(want, v);
  }
  // flash full: shown, but the skipper is told it will not survive a power cut; the stored package is untouched
  const std::string kept = gSimStore["marine"]; s.storeFails = true; syncSpots(s.epoch, false); look(); CHECK(shows("Not saved")); s.ui.show(V_SYNC); look(); CHECK(shows("Not saved")); s.storeFails = false; CHECK(gSimStore["marine"] == kept);
  // old data says so
  bootSpots(); s.ui.show(V_SYNC); look(); CHECK(shows("STALE")); CHECK(shows("Never"));
}
// ---------------------------------------------------------------- the trip there and back
static void setHome(int kind, int harbour, double la = 0, double lo = 0) { MarineSettings m = s.ui.settings(); m.homeKind = (uint8_t)kind; m.homeIdx = (uint8_t)harbour; m.homeLat = la; m.homeLon = lo; s.ui.setSettings(m); s.write("cfg", &m, sizeof m); }
static void hush() { for (int i = 0; i < 6; i++) { for (int k = 0; k < 6 && s.ui.view() == V_ALERT; k++) press(B_OK); gSafetyGate.acknowledgeAll(); s.step(600); } }
static void sail() { fresh(); press(B_OK); go(); CHECK(s.ui.view() == V_EXP); CHECK(s.ui.trip().stage == EX_GOING); hush(); }
static void put(double la, double lo) { s.lat = la; s.lon = lo; s.speedKt = 0; s.throttleKt = 0; }
static double distPx() { float x, y, u, v; s.ui.boatOnScreen(x, y); s.ui.pointOnScreen(s.ui.trip().dest.lat, s.ui.trip().dest.lon, u, v); return hypot(x - u, y - v); }
static void tExpedition() {
  // choosing a spot and saying yes is all it takes
  sail(); const Place d = s.ui.trip().dest; look();
  for (const char* t : { "To: ", "To go", "Bearing", "SOG", "Arrive", "GPS good", "HOME", "Menu" }) CHECK(shows(t));
  // the boat moves over a map that stands still, both ends stay on it, and the numbers follow
  s.autoSteer = true; s.throttleKt = 14; s.step(20000); look();
  int still = 0, frames = 0; double far = s.ui.route().totalM(), px0 = distPx(); float ox, oy, x, y, u, v; s.ui.pointOnScreen(d.lat, d.lon, ox, oy);
  for (int i = 0; i < 400 && s.ui.trip().stage == EX_GOING; i++) {
    s.step(30000); if (s.ui.view() == V_ALERT) hush(); if (s.ui.trip().stage != EX_GOING) break;
    look(); frames++;
    s.ui.boatOnScreen(x, y); s.ui.pointOnScreen(d.lat, d.lon, u, v);
    CHECK(x > 4 && x < 236 && y > 46 && y < EXP_Y - 4); CHECK(u > 4 && u < 236 && v > 46 && v < EXP_Y - 2);
    if (u == ox && v == oy) { still++; CHECK(distPx() <= px0 + 0.01); } px0 = distPx(); ox = u; oy = v;
    s.ui.pointOnScreen(s.lat, s.lon, u, v); CHECK(fabsf(u - x) < 4 && fabsf(v - y) < 4);  // it is drawn where it really is
    CHECK(s.ui.route().totalM() < far); far = s.ui.route().totalM();
    NEAR(s.ui.route().bearing(), NavMath::computeTrueBearingDeg(s.lat, s.lon, d.lat, d.lon), 2);
  }
  CHECK(frames > 20); CHECK(still > frames * 2 / 3); printf("  %d frames on the way, the map stood still for %d\n", frames, still);
  // 6. arrived, by itself
  CHECK(s.ui.trip().stage == EX_REACHED); CHECK(!s.ui.route().active()); hush(); CHECK(s.ui.view() == V_EXP);
  CHECK(NavMath::haversineDistanceMeters(s.lat, s.lon, d.lat, d.lon) < MATSYA_ARRIVE_M + 10);
  look(); CHECK(shows("DESTINATION REACHED")); CHECK(shows("HOME")); CHECK(shows("Stay"));
  // it never goes home by itself
  s.throttleKt = 0; s.step(1200000); CHECK(s.ui.trip().stage == EX_REACHED); CHECK(!s.ui.route().active()); hush(); look(); CHECK(shows("DESTINATION REACHED"));
  press(B_PAGE); look(); CHECK(shows("At: ")); CHECK(!shows("DESTINATION REACHED")); CHECK(shows("Menu")); CHECK(s.ui.trip().stage == EX_REACHED);
  press(B_PAGE); CHECK(s.ui.view() == V_EXP_MENU); look(); for (const char* t : { "Full chart", "Boundaries", "End navigation" }) CHECK(shows(t)); CHECK(!shows("Steer")); press(B_PAGE); CHECK(s.ui.view() == V_EXP);
}
static void tTripBoat() {
  // between two real positions the boat glides, and never runs ahead of the newest
  sail(); s.autoSteer = true; s.throttleKt = 14; s.step(20000); for (int i = 0; i < 10; i++) press(B_UP);
  float x, y, u, v, lo = 9, hi = 0;
  for (int i = 0; i < 60; i++) { s.step(100); look(); s.ui.boatOnScreen(x, y); s.ui.pointOnScreen(s.gps.latitude, s.gps.longitude, u, v); const float q = hypotf(x - u, y - v); lo = fminf(lo, q); hi = fmaxf(hi, q); CHECK(x > 100 && x < 140); }
  CHECK(lo < 0.3f); CHECK(hi > 0.6f && hi < 1.8f);  // 14 kt is 1.4 pixels a second here
  s.step(31000); look(); s.ui.pointOnScreen(s.ui.trip().dest.lat, s.ui.trip().dest.lon, u, v); CHECK(u > 0 && u < 240 && v > 40 && v < EXP_Y);  // after half a minute both ends are back
  // 4. GPS lost: the boat stays where it was last known, the numbers go
  s.gpsMode = GPS_LOST; s.step(8000); hush(); look(); s.ui.boatOnScreen(x, y); const float m = s.ui.route().totalM(); s.step(120000); hush(); look(); s.ui.pointOnScreen(s.gps.latitude, s.gps.longitude, u, v);
  { float a, b; s.ui.boatOnScreen(a, b); CHECK(a == x && b == y); } CHECK(s.ui.route().totalM() == m); CHECK(shows("GPS LOST")); CHECK(shows("--")); CHECK(!shows("GPS good")); CHECK(!shows("\xC2\xB0"));
  for (View w : { V_STEER, V_EXP }) { s.ui.show(w); look(); CHECK(shows("GPS LOST")); }
  CHECK(s.ui.trip().stage == EX_GOING);
  // 5. and back: straight to the real position
  s.gpsMode = GPS_OK; s.step(2500); hush(); look(); s.ui.boatOnScreen(x, y); s.ui.pointOnScreen(s.lat, s.lon, u, v); CHECK(fabsf(x - u) < 3 && fabsf(y - v) < 3); CHECK(shows("GPS good")); CHECK(shows(" km")); CHECK(s.ui.route().totalM() < m);
  // an arrival time only when there is progress: turned away there is none
  s.step(60000); hush(); auto clocks = [] { int n = 0; for (const std::string& q : seen) n += q.size() == 5 && q[2] == ':'; return n; };
  look(); CHECK(clocks() == 2); s.autoSteer = false; s.wantHeading = s.heading + 180; s.step(240000); hush(); look(); CHECK(clocks() == 1);  // only the time of day
  // the heading comes from a calibrated compass, else from the course while moving, else there is none
  s.autoSteer = true; s.step(60000); s.ui.show(V_CHART); s.cmp.calibrated = false; s.step(5000); hush(); s.ui.show(V_CHART); look(); { int n = 0; for (const std::string& q : seen) n += q == "--"; CHECK(n == 1); }  // HDG
  s.cmp.calibrated = true;
}
static void tArrival() {
  Arrival a; GpsFix g; g.valid = true; g.satellites = 9; g.hdop = 1.1f; g.ageMs = 0;
  auto fix = [&](float m, float hdop = 1.1f) { g.lastUpdateMs += 1000; g.hdop = hdop; return a.update(g, m, 3.5f); };
  // one stray position inside the circle is not an arrival
  for (int i = 0; i < 50; i++) { CHECK(!fix(20)); CHECK(!fix(300)); }
  for (int i = 0; i < MATSYA_ARRIVE_FIXES - 1; i++) CHECK(!fix(60)); CHECK(!fix(MATSYA_ARRIVE_M + 1));
  for (int i = 0; i < MATSYA_ARRIVE_FIXES - 1; i++) CHECK(!fix(60)); for (int i = 0; i < 20; i++) CHECK(!a.update(g, 60, 3.5f));  // the same position again does not count
  CHECK(fix(60));
  a.reset(); for (int i = 0; i < 30; i++) { CHECK(!fix(10, 6.2f)); CHECK(a.weak()); } g.satellites = 3; CHECK(!fix(10)); CHECK(a.weak()); g.satellites = 9; g.positionJump = true; CHECK(!fix(10)); g.positionJump = false;
  CHECK(!fix(1000, 6.2f)); CHECK(!a.weak());
  // 7. drifting about 200 m off, with a wandering position
  sail(); const Place d = s.ui.trip().dest; srand(3);
  for (int i = 0; i < 900; i++) { put(d.lat + (200 + rand() % 70 - 35) / 110570.0, d.lon + (rand() % 60 - 30) / 105600.0); s.step(1000); CHECK(s.ui.trip().stage == EX_GOING); }
  // weak GPS on the very spot: it says why nothing is announced, and announces it when the position is good
  hush(); s.gpsMode = GPS_WEAK; put(d.lat, d.lon); s.step(30000); hush(); CHECK(s.ui.trip().stage == EX_GOING); s.ui.show(V_EXP); look(); CHECK(shows("Near, but GPS is weak")); CHECK(shows("GPS weak")); CHECK(!shows("REACHED"));
  s.ui.show(V_WX); s.gpsMode = GPS_OK; s.step(9000); hush(); CHECK(s.ui.trip().stage == EX_REACHED); CHECK(s.ui.view() == V_EXP); look(); CHECK(shows("DESTINATION REACHED"));  // from any page
  // GPS lost while there: still there, nothing new
  s.gpsMode = GPS_LOST; s.step(20000); CHECK(s.ui.trip().stage == EX_REACHED); s.gpsMode = GPS_OK;
  // a question is not torn away by it
  sail(); const Place e = s.ui.trip().dest; s.ui.show(V_EXP); press(B_PAGE); while (s.ui.view() == V_EXP_MENU) { press(B_UP); press(B_OK); } CHECK(s.ui.view() == V_CONFIRM); put(e.lat, e.lon); s.step(9000); CHECK(s.ui.trip().stage == EX_REACHED); CHECK(s.ui.view() == V_CONFIRM); press(B_PAGE); s.step(300); CHECK(s.ui.view() == V_EXP); look(); CHECK(shows("DESTINATION REACHED"));
}
static void tHome() {
  // nothing is made up: without HOME the button explains and asks
  sail(); CHECK(!s.ui.hasHome()); press(B_OK); CHECK(s.ui.view() == V_HOME); CHECK(s.ui.trip().stage == EX_GOING); look(); CHECK(shows("HOME is not set")); CHECK(shows("My position now")); CHECK(shows("Where this trip began"));
  s.ui.show(V_CHART); look(); CHECK(!shows(" km to home")); s.ui.show(V_DATA_DETAIL); s.ui.setDataPage(1); look(); s.ui.show(V_OPTIONS); look(); CHECK(shows("Not set"));
  // where the trip began
  const double la0 = s.ui.trip().startLat, lo0 = s.ui.trip().startLon; NEAR(la0, LA, 0.01);
  const Place d = s.ui.trip().dest; put(d.lat, d.lon); s.step(9000); hush(); CHECK(s.ui.trip().stage == EX_REACHED);
  press(B_OK); CHECK(s.ui.view() == V_HOME); press(B_DOWN); press(B_OK); CHECK(s.ui.hasHome()); NEAR(s.ui.home().lat, la0, 1e-9); NEAR(s.ui.home().lon, lo0, 1e-9); CHECK(s.ui.view() == V_EXP); CHECK(s.ui.trip().stage == EX_REACHED);
  // 8. the destination changes only after yes
  press(B_OK); CHECK(s.ui.view() == V_CHECK); look(); CHECK(shows("Return home?")); CHECK(!s.ui.route().active()); press(B_PAGE); CHECK(s.ui.trip().stage == EX_REACHED);
  press(B_OK); go(); CHECK(s.ui.trip().stage == EX_HOMEWARD); CHECK(s.ui.view() == V_EXP); NEAR(s.ui.route().target().lat, la0, 1e-9); hush(); look(); CHECK(shows("RETURNING HOME")); CHECK(shows("Steer")); CHECK(shows("Bearing"));
  NEAR(s.ui.route().totalM(), NavMath::haversineDistanceMeters(s.lat, s.lon, la0, lo0), 30);
  { const float m = s.ui.route().totalM(); s.autoSteer = true; s.throttleKt = 10; s.step(120000); CHECK(s.ui.route().totalM() < m - 300); }
  // a power cut on the way: still going home, to the same place
  powerCut(); s.step(5000); hush(); CHECK(s.ui.view() == V_RESUME); press(B_OK); CHECK(s.ui.trip().stage == EX_HOMEWARD); CHECK(s.ui.hasHome()); NEAR(s.ui.route().target().lat, la0, 1e-9); CHECK(s.ui.view() == V_EXP);
  // 9. home again
  put(la0, lo0); s.step(9000); hush(); CHECK(s.ui.trip().stage == EX_HOME); CHECK(s.ui.view() == V_EXP); look(); CHECK(shows("HOME REACHED")); CHECK(shows("Finish"));
  press(B_OK); CHECK(s.ui.trip().stage == EX_IDLE); CHECK(s.ui.view() == V_CHART);
  // a harbour as HOME, from the options; HOME on the way there asks first
  fresh(); s.ui.show(V_HOME); press(B_DOWN); press(B_OK); CHECK(s.ui.settings().homeKind == 1 && s.ui.settings().homeIdx == 0); look(); CHECK(shows("HOME saved"));
  powerCut(); s.step(5000); hush(); CHECK(s.ui.hasHome()); syncSpots(s.epoch - 600, false); s.step(5000); hush(); s.ui.show(V_CHART); press(B_OK); go(); CHECK(s.ui.trip().stage == EX_GOING); hush(); const double to = s.ui.route().target().lat;
  press(B_OK); CHECK(s.ui.view() == V_CHECK); look(); CHECK(shows("Return home?")); CHECK(shows("Alibag")); CHECK(s.ui.route().target().lat == to); press(B_PAGE); CHECK(s.ui.view() == V_EXP); CHECK(s.ui.trip().stage == EX_GOING); CHECK(s.ui.route().target().lat == to);
  // my own position, and only from a good one
  s.gpsMode = GPS_WEAK; s.step(3000); hush(); s.ui.show(V_HOME); press(B_OK); CHECK(s.ui.settings().homeKind == 1); look(); CHECK(shows("Needs a GPS position"));
  s.gpsMode = GPS_OK; s.step(3000); hush(); s.ui.show(V_HOME); press(B_OK); CHECK(s.ui.settings().homeKind == 2); NEAR(s.ui.home().lat, s.lat, 1e-4);
  // ending needs a hold
  s.ui.show(V_EXP); press(B_PAGE); press(B_UP); press(B_OK); CHECK(s.ui.view() == V_CONFIRM); press(B_OK); CHECK(s.ui.trip().stage == EX_GOING); press(B_OK, 1000); CHECK(s.ui.trip().stage == EX_IDLE); CHECK(!s.ui.route().active()); CHECK(s.ui.view() == V_CHART);
  // the trip page is one more page while a trip lasts, and the first OK belongs to the warning strip
  sail(); s.ui.show(V_OPTIONS); press(B_PAGE); CHECK(s.ui.view() == V_EXP); s.ui.show(V_CHART); press(B_OK); CHECK(s.ui.view() == V_EXP); press(B_PAGE, 1000); CHECK(s.ui.view() == V_CHART);
  s.ui.show(V_EXP); s.sensors.batteryV = 11.5f; s.step(1500); look(); CHECK(shows("Battery low")); press(B_OK); CHECK(s.ui.view() == V_EXP); press(B_OK); CHECK(s.ui.view() == V_HOME);
  // 16. overboard from every new page; the trip is still there afterwards
  for (View w : { V_EXP, V_EXP_MENU, V_HOME, V_BORDERS, V_BORDER, V_BLOG }) {
    sail(); s.ui.show(w); press(B_UP | B_DOWN, 1800); CHECK(gMarineFeatures.mob().active); CHECK(s.ui.view() == V_MOB); CHECK(s.ui.trip().stage == EX_GOING);
    const Place q = s.ui.trip().dest; put(q.lat, q.lon); s.step(9000); CHECK(s.ui.view() == V_MOB); CHECK(s.ui.trip().stage == EX_REACHED);  // arriving does not cover it
    press(B_OK, 1000); press(B_OK, 1000); CHECK(!gMarineFeatures.mob().active); s.step(500); hush(); CHECK(s.ui.view() == V_EXP);
  }
}
// ---------------------------------------------------------------- boundaries
static int areaOf(int kind) { for (int i = 0; i < gLimits.count(); i++) if (gLimits.area(i).kind == kind) return i; return -1; }
// A place on a border with clear water on both sides of it: m metres towards the good (+) or bad (-) side.
struct Edge { double la, lo, n, e; GeoPt at(double m) const { const GeoPt p = { la + n * m / 110570, lo + e * m / (111320 * cos(la * 0.01745329)) }; return p; } };
static Edge edgeOf(int i, double m) {
  const LimitArea& a = gLimits.area(i); const LimitPt* p = gLimits.pts(i);
  for (int k = 0; k + 1 < a.real; k++) for (double t : { 0.5, 0.3, 0.7 }) {
    Edge g; g.la = (p[k].la + (p[k + 1].la - p[k].la) * t) * 1e-6; g.lo = (p[k].lo + (p[k + 1].lo - p[k].lo) * t) * 1e-6;
    const double dy = (p[k + 1].la - p[k].la) * 110570.0, dx = (p[k + 1].lo - p[k].lo) * 111320.0 * cos(g.la * 0.01745329), L = hypot(dx, dy); if (L < 1) continue;
    g.n = -dx / L; g.e = dy / L;
    if (gLimits.bad(i, g.at(m * 0.1).lat, g.at(m * 0.1).lon)) { g.n = -g.n; g.e = -g.e; }
    bool ok = true;
    for (double q = 0.1; q <= 1.001 && ok; q += 0.1) { const GeoPt x = g.at(m * q), y = g.at(-m * q); ok = !gLimits.bad(i, x.lat, x.lon) && gLimits.bad(i, y.lat, y.lon) && gLimits.distance(i, x.lat, x.lon) > m * q * 0.6 && (isZone(a.kind) || (gLimits.covers(x.lat, x.lon) && gLimits.covers(y.lat, y.lon))); }
    if (ok) return g;
  }
  CHECK(!"no such place"); return Edge();
}
static void at(const Edge& g, double m, int sec) { const GeoPt p = g.at(m); put(p.lat, p.lon); s.step(sec * 1000); }
static int entries(int kind) { int n = 0; const LimitLog& l = s.ui.watch().log(); for (uint32_t i = 0; i < l.n; i++) n += l.e[i].kind == kind && l.e[i].what == LW_ENTER; return n; }
static void tLimitData() {
  CHECK(gLimits.has() && gLimits.builtIn()); CHECK(gLimits.count() == 8);
  for (int k = 0; k < LK_COUNT; k++) CHECK(areaOf(k) >= 0);
  // known places, checked against other maps: off Mumbai is inside 12 NM, 100 km out is beyond 24 NM and inside the EEZ
  const int ts = areaOf(LK_TS12), cz = areaOf(LK_CZ24), ez = areaOf(LK_EEZ), pk = areaOf(LK_INTL);
  CHECK(!gLimits.bad(ts, 18.95, 72.70)); CHECK(gLimits.bad(ts, 18.95, 71.8)); CHECK(gLimits.bad(cz, 18.95, 71.8)); CHECK(!gLimits.bad(ez, 18.95, 71.8)); CHECK(gLimits.bad(ez, 18.0, 64.5)); CHECK(!gLimits.bad(pk, 18.95, 71.8)); CHECK(gLimits.bad(pk, 24.0, 66.5)); CHECK(!gLimits.bad(pk, 22.0, 68.5));
  CHECK(gLimits.zoneAt(16.045, 73.46) >= 0); CHECK(gLimits.zoneAt(LA, LO) < 0); CHECK(gLimits.area(gLimits.zoneAt(19.16, 72.98)).kind == LK_SANCT);
  // distance and crossing agree with each other and with the side
  for (int i = 0; i < gLimits.count(); i++) {
    const double m = gLimits.area(i).kind >= LK_CORE ? 60 : 3000; const Edge g = edgeOf(i, m);
    const GeoPt a = g.at(m), b = g.at(-m); float c = gLimits.crossing(i, a, b); CHECK(c > 0); CHECK(gLimits.distance(i, a.lat, a.lon) <= c + 3); NEAR(c, m, m * 0.12); CHECK(gLimits.crossing(i, a, g.at(m * 0.5)) < 0);
  }
  float where; const GeoPt off = { 22.3, 67.6 }, sea = { LA, LO }, sea2 = { 18.2, 72.5 }; CHECK(gLimits.onRoute(sea, sea2, where) < 0);
  { const Edge g = edgeOf(pk, 20000); const int h = gLimits.onRoute(g.at(20000), g.at(-20000), where); CHECK(h == pk); CHECK(where > 10000); } (void)off;
  // a file from the server is checked to the last bit before it replaces anything
  std::string f; { std::ifstream in("../backend/static/offline/maritime-limits.bin", std::ios::binary); std::stringstream q; q << in.rdbuf(); f = q.str(); }
  CHECK(f.size() > 5000); Limits l; std::vector<uint8_t> b(f.begin(), f.end());
  CHECK(l.load(b.data(), b.size())); CHECK(!l.builtIn()); CHECK(l.count() == 8);
  int taken = 0; for (size_t i = 0; i < b.size(); i++) { b[i] ^= 1 << (i % 8); taken += l.load(b.data(), b.size()); b[i] ^= 1 << (i % 8); } CHECK(taken == 0); CHECK(l.count() == 8);
  for (size_t n : { (size_t)0, (size_t)4, (size_t)47, (size_t)400, b.size() - 1 }) CHECK(!l.load(b.data(), n));
  // in flash: used after a restart when it is newer than the firmware's own; damaged or not newer, the built-in copy stays
  CHECK(!gLimits.loadNewer(b.data(), b.size())); boot(); s.write("limits", b.data(), b.size()); powerCut(); CHECK(gLimits.builtIn());
  { LimitHead h; memcpy(&h, b.data(), sizeof h); h.retrieved += 86400; memcpy(b.data(), &h, sizeof h); const uint32_t c = crc32(b.data(), b.size() - 4); memcpy(b.data() + b.size() - 4, &c, 4); }
  boot(); s.write("limits", b.data(), b.size()); powerCut(); CHECK(!gLimits.builtIn()); gSimStore["limits"][3000] ^= 4; powerCut(); CHECK(gLimits.has() && gLimits.builtIn());
  CHECK(!gLimits.old(gLimits.retrieved() + 86400)); CHECK(gLimits.old(gLimits.retrieved() + (MATSYA_LIMIT_MAX_AGE_DAYS + 1) * 86400u)); CHECK(!gLimits.old(0));
}
static void tBorders() {
  // 11. every border that is warned about: near, over, back, with the right words, and only then
  static const struct { int kind; const char *near, *over, *brief; } K[] = {
    { LK_INTL, "APPROACHING MARITIME BOUNDARY", "MARITIME BOUNDARY CROSSED", "Boundary crossed" }, { LK_EEZ, "", "EEZ BOUNDARY CROSSED", "Boundary crossed" },
    { LK_CORE, "", "ENTERED MARINE PROTECTED AREA", "In a protected area" }, { LK_SANCT, "", "ENTERED MARINE PROTECTED AREA", "In a protected area" }, { LK_BUFFER, "", "ENTERED MARINE PROTECTED AREA", "In a protected area" }, { LK_ESZ, "", "ENTERED RESTRICTED ZONE", "In a protected area" } };
  for (auto& q : K) {
    boot(); const int i = areaOf(q.kind); const bool zone = q.kind >= LK_CORE; const double m = zone ? 100 : 4000; const Edge g = edgeOf(i, m);
    if (!zone) { at(g, 60000, 8); hush(); CHECK(s.ui.watch().at(i).side == 0); }
    at(g, m, 8); CHECK(s.ui.watch().at(i).side == 0); CHECK(s.ui.watch().at(i).near); CHECK(entries(q.kind) == 0);
    CHECK(!(s.ui.view() == V_ALERT && s.ui.watch().at(i).side)); look(); if (!zone) CHECK(shows("Boundary near"));
    hush(); s.ui.show(V_CHART); s.step(3000); CHECK(s.ui.view() == V_CHART);  // seen: no repeat
    at(g, -m, 8); CHECK(s.ui.watch().at(i).side == 1); CHECK(entries(q.kind) == 1); CHECK(s.ui.view() == V_ALERT);
    { bool there = false; for (int k = 0; k < 4 && s.ui.view() == V_ALERT; k++) { look(); std::string all; for (const std::string& t : seen) all += t + " "; if (all.find(q.over) != std::string::npos && all.find(gLimits.area(i).name) != std::string::npos) { there = true; CHECK(all.find(gLimits.area(i).src) != std::string::npos); CHECK(shows(gLimits.area(i).official ? "Dated" : "Calculated, not official")); } press(B_OK); s.step(700); } CHECK(there); if (!there) printf("  %s\n", gLimits.area(i).name); }
    // answered: no more screens, but a boundary that is still crossed stays in the strip when it is critical
    s.ui.show(V_CHART); s.step(5000); CHECK(s.ui.view() == V_CHART); look(); if (q.kind == LK_INTL) CHECK(shows(q.brief));
    s.ui.show(V_ALERTS); look(); CHECK(shows(q.brief));
    if (zone) { at(g, 100, 8); CHECK(s.ui.watch().at(i).side == 0); } else { at(g, 4000, 8); CHECK(s.ui.watch().at(i).side == 0); }
    { const LimitEvent& e = s.ui.watch().event(); CHECK(e.what == LW_LEAVE || !strcmp(e.name, "")); (void)e; }
    s.ui.show(V_BLOG); look(); CHECK(shows(gLimits.area(i).name)); CHECK(shows(zone ? "Left" : "Came back over"));
    const uint32_t n = s.ui.watch().log().n; powerCut(); CHECK(s.ui.watch().log().n == n);  // the list survives a restart
  }
  // the entry warning stays when the boat drifts out again before anybody looked
  boot(); { const int i = areaOf(LK_CORE); const Edge g = edgeOf(i, 100); at(g, 100, 8); hush(); at(g, -100, 8); CHECK(s.ui.view() == V_ALERT); at(g, 100, 60); CHECK(s.ui.watch().at(i).side == 0); CHECK(s.ui.view() == V_ALERT); bool out = false; for (int k = 0; k < 3 && s.ui.view() == V_ALERT; k++) { look(); out |= shows("Now outside again"); press(B_OK); s.step(700); } CHECK(out); s.step(3000); CHECK(s.ui.view() != V_ALERT); }
  // 13. drifting across the line for half an hour: one entry, one screen
  for (int kind : { LK_INTL, LK_BUFFER }) {
    boot(); const int i = areaOf(kind); const Edge g = edgeOf(i, 150); at(g, 100, 8); hush(); at(g, -40, 8); CHECK(entries(kind) == 1); hush(); s.ui.show(V_CHART); srand(5); int screens = 0; const uint32_t n = s.ui.watch().log().n;
    for (int k = 0; k < 1800; k++) { at(g, rand() % 90 - 45, 1); if (s.ui.view() == V_ALERT) { screens++; hush(); s.ui.show(V_CHART); } }
    CHECK(screens == 0); CHECK(s.ui.watch().log().n == n); CHECK(entries(kind) == 1);
  }
  // one wild position does not raise anything
  boot(); { const int i = areaOf(LK_CORE); const Edge g = edgeOf(i, 100); at(g, 100, 8); hush(); for (int k = 0; k < 40; k++) { at(g, -100, 1); at(g, 100, 3); } CHECK(entries(LK_CORE) == 0); CHECK(s.ui.watch().at(i).side == 0); }
  // weak GPS beside a line: says it cannot tell, decides nothing, and clears nothing
  boot(); { const int i = areaOf(LK_INTL); const Edge g = edgeOf(i, 4000); at(g, 4000, 8); hush(); s.gpsMode = GPS_WEAK; at(g, -4000, 20); CHECK(entries(LK_INTL) == 0); CHECK(s.ui.watch().unsure()); s.ui.show(V_ALERTS); look(); CHECK(shows("Border uncertain"));
    s.gpsMode = GPS_OK; at(g, -4000, 8); CHECK(s.ui.view() == V_ALERT); hush(); s.gpsMode = GPS_LOST; s.step(60000); CHECK(s.ui.watch().at(i).side == 1); CHECK(s.ui.watch().unsure()); s.gpsMode = GPS_OK; }
  // steaming at it: warned minutes before, by the course
  boot(); { const int i = areaOf(LK_INTL); const Edge g = edgeOf(i, 30000); const GeoPt p = g.at(21000); put(p.lat, p.lon); s.heading = s.wantHeading = NavMath::wrap360((float)(atan2(-g.e, -g.n) * 57.29578)); s.throttleKt = 14; s.step(5000); hush(); CHECK(s.ui.watch().at(i).side == 0); bool near = false; int t = 0; for (; t < 7200 && s.ui.watch().at(i).side == 0; t += 10) { s.step(10000); near |= s.ui.watch().at(i).near; } CHECK(near); CHECK(s.ui.watch().at(i).side == 1); CHECK(t > 1200); CHECK(s.ui.view() == V_ALERT); }
  // 12 and 24 NM are told once, in passing, never as a warning
  boot(); { const int i = areaOf(LK_TS12); const Edge g = edgeOf(i, 1000); at(g, 500, 8); hush(); s.ui.show(V_CHART); at(g, -500, 4); CHECK(s.ui.view() == V_CHART); look(); CHECK(shows("Outside 12 NM now")); CHECK(s.ui.watch().crossed(gLimits, false) < 0); at(g, 500, 4); look(); CHECK(shows("Inside 12 NM now")); }
}
static void tBorderPages() {
  // 14. no data, old data, no data here: each is said, and never shown as clear water
  boot(); gLimits.clear(); s.ui.limitsChanged(); s.step(1500); s.ui.show(V_ALERTS); look(); CHECK(shows("Boundary data missing or old")); s.ui.show(V_BORDERS); look(); CHECK(shows("No boundary data here")); gLimits.useBuiltIn(); s.ui.limitsChanged();
  boot(); s.boot(gLimits.retrieved() + 400 * 86400u, LA, LO); s.step(6000); s.ui.show(V_ALERTS); look(); CHECK(shows("Boundary data missing or old")); s.ui.show(V_BORDERS); look(); CHECK(shows("Old data"));
  boot(); s.step(1000); s.ui.show(V_ALERTS); look(); CHECK(!shows("Boundary data missing or old")); s.ui.show(V_BORDERS); look(); CHECK(shows("Data of")); CHECK(shows("2026")); CHECK(shows("Maharashtra"));
  boot(); put(8.0, 76.0); s.step(6000); s.ui.show(V_ALERTS); look(); CHECK(shows("Boundary data missing or old")); sail(); put(8.0, 76.0); s.step(6000); hush(); s.ui.show(V_EXP); look(); CHECK(shows("No boundary data here"));
  // every boundary has a page with its source, and what it is based on
  boot(); s.ui.show(V_BORDERS); press(B_OK); CHECK(s.ui.view() == V_BORDER); for (int i = 0; i < gLimits.count(); i++) { look(); CHECK(shows(gLimits.area(i).name)); CHECK(shows(gLimits.area(i).src)); CHECK(shows(gLimits.area(i).official ? "From a government notice" : "Calculated, not official")); CHECK(shows("Not for legal use")); press(B_DOWN); }
  // 10. the lines are on the map, each where the data says, in all three colour sets, and can be switched off
  for (int th = 0; th < 3; th++) for (int i = 0; i < gLimits.count(); i++) {
    boot(); MarineSettings m = s.ui.settings(); m.theme = (uint8_t)th; s.ui.setSettings(m); const bool zone = isZone(gLimits.area(i).kind); const Edge g = edgeOf(i, zone ? 60 : 1000);
    at(g, 0, 6); hush(); s.ui.show(V_CHART); s.ui.setZoom(zone ? 1 : 5); s.step(1500); look(); static Color on[SCR_W * SCR_H]; memcpy(on, px, sizeof px);
    m = s.ui.settings(); m.showLimits = m.showMpa = false; s.ui.setSettings(m); look(); int diff = 0; float x, y; s.ui.boatOnScreen(x, y);
    for (int dy = -45; dy <= 45; dy++) for (int dx = -45; dx <= 45; dx++) { const int k = ((int)y + dy) * SCR_W + (int)x + dx; diff += on[k] != px[k]; } CHECK(diff > 40);
  }
  // a route across the India-Pakistan line needs a hold, one through a zone says so
  boot(); { const int i = areaOf(LK_INTL); const Edge g = edgeOf(i, 20000); const GeoPt to = g.at(-15000); gMarineFeatures.addWaypoint(to.lat, to.lon, 0, "WPT", false); at(g, 15000, 8); hush(); s.ui.show(V_PLACES); look(); press(B_OK); press(B_OK); CHECK(s.ui.view() == V_CHECK); press(B_OK); CHECK(!s.ui.route().active()); press(B_OK, 1000); CHECK(s.ui.route().active()); }
  fresh(); { const int i = areaOf(LK_BUFFER); const GeoPt z = edgeOf(i, 100).at(-100); gMarineFeatures.addWaypoint(z.lat, z.lon, 0, "WPT", false); put(15.95, 73.30); s.step(5000); hush(); s.ui.show(V_PLACES); press(B_OK); press(B_OK); CHECK(s.ui.view() == V_CHECK); look(); CHECK(shows("Crosses")); }
}
static bool redOnly() {
  for (Color c : px) { const int r = c >> 11, g = (c >> 5 & 63) / 2, b = c & 31; if (g > r / 2 + 1 || b > r / 2 + 1) return false; }
  return true;
}
// Every screen, in every colour, language and unit set, with no alert, a warning strip, and missing data.
static void tScreens() {
  static Color full[SCR_W * SCR_H], half[SCR_W * 40];
  int pages = 0;
  std::vector<std::string> bad;
  for (int state = 0; state < 9; state++) {  // 4: a valid prediction with a recommended spot; 5-8: on a trip, with a zone, the India-Pakistan line, weak GPS and home
    boot(state != 2);
    s.throttleKt = 6; s.step(90000);
    if (state == 1) { weather(2.9f, 27); s.step(1500); for (int i = 0; i < 4 && s.ui.view() == V_ALERT; i++) press(B_OK); }
    if (state == 2) s.compassFitted = false;
    if (state == 3) { openAct(2); press(B_OK); press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 1000); s.sensors.batteryV = 12.3f; s.sensors.waterC = 27.1f; s.sensors.engineC = 102.4f; s.gpsMode = GPS_LOST; }
    s.step(8000);
    if (state == 1) syncSpots(s.epoch, false, PFZ_SAMPLE_COUNT, s.epoch + 86400);
    if (state == 4) { syncSpots(s.epoch - 600, false, PFZ_SAMPLE_COUNT, s.epoch + 86400); s.step(5000); gSafetyGate.acknowledgeAll(); s.step(600); CHECK(s.ui.recommendState() == RS_OK); }
    if (state == 3) syncSpots(s.epoch - 9 * 86400, false, PFZ_SAMPLE_COUNT, s.epoch - 86400);
    if (state >= 5) {
      sail(); const Place d = s.ui.trip().dest;
      if (state == 5) { at(edgeOf(areaOf(LK_CORE), 100), 100, 8); hush(); at(edgeOf(areaOf(LK_CORE), 100), -100, 8); CHECK(s.ui.view() == V_ALERT); }
      if (state == 6) { setHome(2, 0, LA, LO); at(edgeOf(areaOf(LK_INTL), 100), -100, 8); CHECK(s.ui.view() == V_ALERT); }
      if (state == 7) { put(d.lat, d.lon); s.step(8000); hush(); CHECK(s.ui.trip().stage == EX_REACHED); setHome(1, 4); s.gpsMode = GPS_WEAK; s.step(6000); }
      if (state == 8) { setHome(1, 8); put(LA, LO - 0.05); s.step(4000); hush(); s.ui.show(V_EXP); press(B_OK); go(); CHECK(s.ui.trip().stage == EX_HOMEWARD); }
    }
    const int zoneAt = gMarineStore.pfzCount ? (int)MAX_RUNTIME_CELLS + 1 : 5;
    for (int mode = 0; mode < 12; mode++) {
      MarineSettings m = s.ui.settings();
      m.theme = (uint8_t)(mode % 3); m.marathi = mode / 3 % 2; m.tempF = m.speedKmh = m.unitsNm = m.pressMbar = mode / 6; m.depthUnit = (uint8_t)(mode / 6 * 2); m.spotScores = mode / 6;
      strcpy(m.wifiSsid, mode / 6 ? "Harbour office Wi-Fi" : "");
      s.ui.setSettings(m);
      for (int v = 0; v < V_COUNT; v++) {
        const int subs = v == V_WX_DETAIL ? G_COUNT * 3 : v == V_DATA_DETAIL ? DATA_PAGES : v == V_CHART || v == V_SPOTS ? ZOOMS : v == V_SPOT ? 20 : v == V_PAN ? 3 : v == V_CHECK ? 4 : v == V_BORDER ? gLimits.count() : v == V_BORDERS ? 9 : v == V_HOME ? 13 : v == V_OPTIONS ? 13 : v == V_LAYERS ? 10 : v == V_EXP_MENU ? 8 : v == V_WIFI ? 3 : 1;
        for (int k = 0; k < subs; k++) {
          s.ui.show((View)v);
          if (v == V_WX_DETAIL) s.ui.setWxPage(k / 3, k % 3);
          if (v == V_DATA_DETAIL) s.ui.setDataPage(k);
          if (v == V_CHART || v == V_SPOTS) s.ui.setZoom(k);
          if (v == V_SPOTS) s.ui.chooseSpot(s.ui.spotInOrder(k));
          if (v == V_SPOT) { s.ui.chooseSpot(k < 5 ? 0 : k < 10 ? 30 : k < 15 ? zoneAt : gMarineStore.namedCount > 1 ? NAMED_AT + 1 : 60); s.ui.setSpotPage(k % 5); }
          if (v == V_CHECK && k) { gSafetyGate.acknowledgeAll(); s.ui.show(V_SPOT); s.ui.chooseSpot(k == 1 ? 0 : k == 2 ? zoneAt : 30); press(B_OK); }
          if (v == V_PAN && k) { gSafetyGate.acknowledgeAll(); s.ui.show(V_SPOTS); s.ui.chooseSpot(s.ui.spotInOrder(0)); press(B_OK, 1000); if (k == 2) press(B_OK, 1000); }
          if ((v == V_BORDER || v == V_BORDERS || v == V_HOME || v == V_OPTIONS || v == V_LAYERS || v == V_EXP_MENU) && !(mode % 3)) for (int q = 0; q < k; q++) s.ui.key(K_DOWN);
          if (v == V_WIFI) { s.wifiSetup(k > 0); s.wifi.known = 5; strcpy(s.wifi.saved, k == 2 ? "Harbour office Wi-Fi" : ""); }
          const int before = gTextOverflows;
          s.render(px);
          pages++;
          if (gTextOverflows != before) { char b[120]; snprintf(b, sizeof b, "view %d/%d state %d mode %d: %s", v, k, state, mode, gTextOverflowLast); bad.push_back(b); }
          if (m.theme == TH_RED && !redOnly()) { char b[60]; snprintf(b, sizeof b, "view %d/%d not red only", v, k); bad.push_back(b); }
          if (mode == 0) {  // the strip height must not change a single pixel
            s.ui.prepare();
            for (int y = 0; y < SCR_H; y += 40) { Canvas c(half, y, 40); s.ui.draw(c); memcpy(full + y * SCR_W, half, sizeof half); }
            if (memcmp(full, px, sizeof px)) { char b[60]; snprintf(b, sizeof b, "view %d/%d state %d strips differ", v, k, state); bad.push_back(b); }
          }
        }
      }
    }
  }
  for (size_t i = 0; i < bad.size() && i < 25; i++) printf("  %s\n", bad[i].c_str());
  CHECK(bad.empty());
  printf("  %d screens drawn, %d problems\n", pages, (int)bad.size());
}
static void tUnits() {
  gUnits = Units(); char b[16];
  fDist(b, 16, 850); CHECK(!strcmp(b, "850 m")); gUnits.nm = true; fDist(b, 16, 18520); CHECK(!strcmp(b, "10 nm") || !strcmp(b, "10.0 nm"));
  gUnits.kmh = true; NEAR(uSpeed(10), 18.52, 0.01); gUnits.tempF = true; NEAR(uTemp(30), 86, 0.01); gUnits.depth = DU_FATHOM; NEAR(uDepth(18.288f), 10, 0.01); gUnits.depth = DU_FT; NEAR(uDepth(10), 32.8, 0.05);
  gUnits = Units();
}

int main(int argc, char** argv) {
#ifdef HAVE_JSON
  if (argc > 1) gBundleFile = argv[1];
#else
  (void)argc; (void)argv;
#endif
  test("buttons: press, hold, repeat, overboard combination", tButtons);
  test("route: legs, off-track side, arrival", tRoute);
  test("chart: land, depth bands, crossings", tChart);
  test("weather pack: checks, hours, missing, age, warnings, sun", tWeather);
  test("weather without a clock", tWeatherNoClock);
  test("Wi-Fi: list, server address, setup screen", tWifi);
  test("units", tUnits);
  test("missing or old data is never shown as safe or measured", tMissing);
  test("GPS lost and restored", tGpsLost);
  test("person overboard", tMob);
  test("trip, power cut, history", tTrip);
  test("alerts on every screen", tAlerts);
  test("no accidental actions, Page order", tNoAccidents);
  test("fishing spots: on the map, in place, grouped", tSpotsOnMap);
  test("fishing spots: choosing with the buttons", tSpotChoose);
  test("recommended spot: balance of strength and distance, one, none, boat moves", tRecommend);
  test("recommended spot: no GPS, no claims", tRecNoGps);
  test("recommended spot: expired, synced, failed sync, unsafe", tRecValid);
  test("quick select: two presses, then under way", tQuickSelect);
  test("explore the map: spot to spot and with the cross", tExplore);
  test("fishing spots: details", tSpotDetails);
  test("fishing spots: go there and stop", tSpotGo);
  test("fishing spots: filters and order, kept after a power cut", tSpotFilters);
  test("fishing spots: age, flash copy, zones, damaged file", tSpotAge);
  test("fishing spots: reading the server's answer", tSpotJson);
  test("flash: power cut at every byte, bad flash, full flash", tFlashStore);
  test("marine package: stored whole, all 97 squares, zones and named places, going there", tPackage);
  test("trip: the boat moves on the map, both ends in view, arrival", tExpedition);
  test("trip: smooth movement, GPS lost and back, heading", tTripBoat);
  test("trip: arrival needs several good positions", tArrival);
  test("trip: HOME set, asked, reached; overboard on the way", tHome);
  test("boundaries: data, geometry, damaged files", tLimitData);
  test("boundaries: near, crossed, zones, drift, weak GPS", tBorders);
  test("boundaries: missing and old data, pages, lines on the map, route check", tBorderPages);
  test("colours by the sun", tColours);
  test("chlorophyll from the satellite, with its date", tChlorophyll);
  test("every screen fits", tScreens);
  printf("%d checks, %d failed\n", gChecks, gFail);
  return gFail ? 1 : 0;
}
