#include "sim.h"
#include <math.h>
#include <new>
#include <string.h>
#include "../src/nav_engine.h"
using namespace mui;

SimStore gSimStore;

void Sim::boot(uint32_t e, double la, double lo) {
  // Everything that lives in RAM on the device starts again.
  gMarineFeatures.~MarineFeaturesManager(); new (&gMarineFeatures) MarineFeaturesManager();
  gSafetyGate.reset();
  gMarineStore.initFromEmbeddedFallback();
  gMarineStore.pfzCount = 0;  // the bundled fishing zone points are only examples
  gWx.clear();
  gLimits.useBuiltIn();
  { SimStore::iterator i = gSimStore.find("limits"); if (i != gSimStore.end()) gLimits.loadNewer((const uint8_t*)i->second.data(), i->second.size()); }
  ui.~Plotter(); new (&ui) Plotter();
  btn = Buttons();
  ms = 1000; epoch = e; msAcc = stepAcc = 0;
  lat = la; lon = lo; speedKt = 0; gpsMs = 0; fails = 0; err[0] = 0; syncAsked = false;
  gps = GpsFix(); cmp = CompassState(); sync = SyncProgress();
  cmp.calibrated = true;
  MarineSettings s;
  s.theme = TH_DAY;
  s.showGrid = false;
  read("cfg", &s, sizeof s);
  gMarineFeatures.begin(false, s.anchorRadiusM);
  static WxPack p;
  if (read("wx", &p, sizeof p)) gWx.load(&p, sizeof p);
  ui.begin(this, s, ms);
  ui.setDemo(true);
  ui.weatherChanged();
}
bool Sim::read(const char* n, void* p, size_t sz) {
  SimStore::iterator i = gSimStore.find(n);
  if (i == gSimStore.end() || i->second.size() != sz) return false;
  memcpy(p, i->second.data(), sz);
  return true;
}
void Sim::syncDone(bool ok, const char* e) {
  sync.active = false; sync.success = ok; sync.pct = ok ? 100 : 0;
  strncpy(err, ok ? "" : e, sizeof err - 1);
  if (ok) { fails = 0; ui.weatherChanged(); ui.setClock(epoch); } else fails++;
}

void Sim::move(float dt) {
  float want = wantHeading;
  if (autoSteer) {
    const MobState& m = gMarineFeatures.mob();
    if (m.active && m.posKnown) want = NavMath::computeTrueBearingDeg(lat, lon, m.lat, m.lon);
    else if (ui.route().active()) want = NavMath::computeTrueBearingDeg(lat, lon, ui.route().target().lat, ui.route().target().lon);
  }
  if (cmp.calibrating) want = heading + 90;
  float d = NavMath::wrap180(want - heading), lim = 12 * dt;
  d = d > lim ? lim : d < -lim ? -lim : d;
  heading = NavMath::wrap360(heading + d);
  turned += fabsf(d);
  if (cmp.calibrating) {
    cmp.calProgressPct = (uint8_t)fminf(100, turned / 3.6f);
    if (cmp.calProgressPct >= 100) { cmp.calibrating = false; cmp.calibrated = true; }
  }
  float dv = throttleKt - speedKt;
  lim = 1.5f * dt;
  speedKt += dv > lim ? lim : dv < -lim ? -lim : dv;
  const float a = heading * 0.01745329f, q = driftDeg * 0.01745329f;
  const float vn = speedKt * cosf(a) + driftKt * cosf(q), ve = speedKt * sinf(a) + driftKt * sinf(q);  // knots
  const double nla = lat + vn * 0.51444 * dt / 110570.0, nlo = lon + ve * 0.51444 * dt / (111320.0 * cos(lat * 0.01745329));
  if (chartIsLand(nla, nlo) && !chartIsLand(lat, lon)) speedKt = 0; else { lat = nla; lon = nlo; }  // aground

  if (gpsMode == GPS_LOST || ms < 4000) {
    gps.valid = false;
    if (ms < 4000) gps.satellites = 2; else gps.satellites = 0;
  } else if (ms - gpsMs >= 1000 || !gps.valid) {
    gpsMs = ms;
    gps.valid = true;
    gps.latitude = lat; gps.longitude = lon;
    gps.sogKnots = sqrtf(vn * vn + ve * ve);
    if (gps.sogKnots > 0.3f) gps.cogDeg = NavMath::wrap360(atan2f(ve, vn) * 57.29578f);
    gps.satellites = gpsMode == GPS_WEAK ? 4 : 9;
    gps.hdop = gpsMode == GPS_WEAK ? 6.2f : 1.1f;
    gps.altitudeM = 2; gps.altitudeValid = true;
    int y, mo, dd, h, mi;
    civil(epoch, y, mo, dd, h, mi);  // local time, like the real GPS module code
    gps.year = (uint16_t)y; gps.month = (uint8_t)mo; gps.day = (uint8_t)dd;
    gps.hourIst = (uint8_t)h; gps.minuteIst = (uint8_t)mi; gps.secondIst = (uint8_t)(epoch % 60);
    gps.timeValid = true;
    gps.lastUpdateMs = ms;
  }
  cmp.sensorReady = compassFitted;
  if (compassFitted) cmp.trueHeading = heading;
}

void Sim::step(uint32_t dt) {
  for (stepAcc += dt; stepAcc >= 20; stepAcc -= 20) {
    ms += 20;
    ui.key(btn.poll(raw, ms));
    ui.setButtons(btn.down(), btn.mobPct(ms));
    msAcc += 20;
    if (msAcc % 1000 == 0) epoch++;
    if (msAcc % 100) continue;
    move(0.1f);
    gMarineFeatures.update(gps, false, ms);
    ui.tick(gps, cmp, sensors, sync, fails, err, ms);
  }
}
void Sim::render(Color* px) {
  ui.prepare();
  for (int y = 0; y < SCR_H; y += STRIP_H) {
    Canvas c(px + y * SCR_W, y, STRIP_H);
    ui.draw(c);
  }
}

void makeSampleWeather(WxPack& p, uint32_t epoch, float wave, float wind) {
  memset(&p, 0, sizeof p);
  p.magic = 0x3458574Du; p.version = 1; p.headerSize = offsetof(WxPack, v);
  p.t0 = epoch / 3600 * 3600 - 24 * 3600; p.generated = epoch - 1200;
  p.hours = WX_HOURS; p.vars = WX_VARS; p.districts = WX_DISTRICTS;
  p.warn = WARN_NONE; p.flags = 0x83;
  strcpy(p.warnSource, "SAMPLE");
  static const struct { const char* n; float la, lo; } D[WX_DISTRICTS] = {
    { "Palghar", 19.6f, 72.5f }, { "Mumbai", 18.95f, 72.65f }, { "Raigad", 18.4f, 72.75f }, { "Ratnagiri", 17.0f, 73.1f }, { "Sindhudurg", 16.0f, 73.3f } };
  for (int d = 0; d < WX_DISTRICTS; d++) {
    strcpy(p.d[d].name, D[d].n); p.d[d].lat = D[d].la; p.d[d].lon = D[d].lo;
    for (int h = 0; h < WX_HOURS; h++) {
      const float x = (h - 24) / 24.0f * 6.2832f, s = sinf(x), k = sinf(x * 0.43f + d);
      const float w = fmaxf(1, wind * (1 + 0.25f * s + 0.1f * k)), wv = fmaxf(0.2f, wave * (1 + 0.2f * k + 0.1f * s));
      const float f[WX_VARS] = { 28 + 2.5f * s, 72 - 8 * s, 1010 + 1.6f * sinf(2 * x), 14 + 2 * k, h % 24 > 15 && h % 24 < 18 ? 0.6f : 0, (float)(h % 24 > 15 && h % 24 < 18 ? 61 : 2),
        40 + 20 * k, fmaxf(0, 7 * s), w, w * 1.35f, 300 + 15 * k, wv, 8 + k, 265 + 8 * k, wv * 0.7f, 11 + k, 240 + 6 * k,
        0.8f + 0.5f * sinf(2 * x), s > 0 ? 345.0f : 165.0f, 28.4f + 0.3f * k, 1.6f * sinf(h * 0.5059f) };
      for (int v = 0; v < WX_VARS; v++) p.v[d][v][h] = (int16_t)lroundf(f[v] * kWxScale[v]);
    }
  }
  p.crc = crc32(&p, offsetof(WxPack, crc));
}
