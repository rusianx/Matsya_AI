// Waypoint list, options, sync, compass setup, anchor watch, alerts and the questions.
#include "ui.h"
#include <math.h>
#include <string.h>
#include "../nav_engine.h"

namespace mui {

void Plotter::rowPlace(int i, Row& r) {
  const Place& p = list_[i];
  r.a = placeName(p);
  char b[16];
  if (havePos_) {
    fDist(b, sizeof b, p.kind == PK_ROUTE && gps_.valid ? route_.totalM() : distTo(p));
    r.b.add(b);
    r.brg = brgTo(p);
    r.sub.fmt("%03d\xC2\xB0  ", (int)lroundf(r.brg) % 360);
  }
  if (isHome(p)) r.sub.add(T_X_HOME);
  else if (p.kind == PK_HARBOUR) r.sub.add(T_HARBOUR);
  else if (p.kind == PK_FISH) r.sub.add(T_FISH_NOTE);
  else if (p.kind == PK_ROUTE) { r.sub = Line(T_NEXT_PT).add(": ").add(placeName(route_.target())); if (route_.count() > 1) r.sub.fmt(" (%d)", route_.leg() + 1); }
  else {
    int lo, hi;
    if (chartDepthBand(p.lat, p.lon, lo, hi)) { if (hi) r.sub.fmt("%.0f\xE2\x80\x93%.0f %s", uDepth(lo), uDepth(hi), nDepth()); else r.sub.fmt(">%.0f %s", uDepth(lo), nDepth()); }
  }
}

// ---------------------------------------------------------------- options
enum { O_COLOUR, O_LANG, O_UNITS, O_LAYERS, O_SPOTS, O_LIMITS, O_HOME, O_BORDERS, O_ANCHOR, O_SYNC, O_COMPASS, O_ALERTS, O_DEVICE };
void Plotter::rowOption(int i, Row& r) {
  static const Tx k[] = { T_COLOURS, T_LANGUAGE, T_UNITS, T_LAYERS, T_SPOTS, T_LIMITS, T_X_HOME, T_B_TITLE, T_ANCHOR, T_SYNC, T_COMPASS_SET, T_ALERTS, T_DEVICE };
  static const Tx th3[] = { T_DAY, T_NIGHT, T_RED, T_AUTO_SUN };
  r.a.add(k[i]);
  switch (i) {
    case O_COLOUR: r.b.add(th3[set_.theme % 4]); break;
    case O_LANG: r.b.add(T_THIS_LANG); break;
    case O_UNITS: r.b.fmt("%s %s", nDist(), nSpeed()); r.more = true; break;
    case O_LIMITS: r.b.fmt("%.1f m, %.0f %s", set_.maxWaveM, uSpeed(set_.maxWindKnots), nSpeed()); r.more = true; break;
    case O_SPOTS: if (set_.showPfz) r.b.fmt("%d", spotsShown()); else r.b.add(T_OFF); r.more = true; break;
    case O_HOME: r.b = homeName(); r.more = true; break;
    case O_ANCHOR: r.b.add(gMarineFeatures.anchor().active ? T_ON : T_OFF); r.more = true; break;
    case O_SYNC: if (gWx.has() && epoch_) { if (gWx.ageSec(epoch_) < 172800) r.b.fmt("%u h", (unsigned)(gWx.ageSec(epoch_) / 3600)); else r.b.fmt("%u d", (unsigned)(gWx.ageSec(epoch_) / 86400)); } else r.b.add(gWx.has() ? T_READY : T_NEVER); r.more = true; break;
    case O_COMPASS: r.b.add(ms_ - cmpOkMs_ > 3000 ? T_NOT_FOUND : cmp_.calibrated ? T_READY : T_CAL_NEED); r.more = true; break;
    case O_ALERTS: {
      int n = 0;
      for (int j = 0; j < gSafetyGate.activeCount(); j++) if (gSafetyGate.activeAt(j)->severity >= SG_WARNING) n++;
      r.b.fmt("%d", n); r.more = true; break;
    }
    default: r.more = true; break;
  }
}
bool* Plotter::layer(int i) {
  bool* k[10] = { &set_.showBathy, &set_.showSoundings, &set_.showHazards, &set_.showLanding, &set_.showPfz, &set_.showTrack, &set_.showWaypoints, &set_.showLimits, &set_.showMpa, &set_.showGrid };
  return k[i];
}
void Plotter::rowLayer(int i, Row& r) {
  static const Tx k[10] = { T_L_DEPTH, T_L_LINES, T_L_HAZARD, T_L_HARBOUR, T_L_FISH, T_L_TRACK, T_L_MARKS, T_B_LAYER, T_L_MPA, T_L_GRID };
  r.a.add(k[i]);
  r.b.add(*layer(i) ? T_ON : T_OFF);
  r.more = layer(i) == &set_.showPfz;  // has its own filters
}
void Plotter::rowUnit(int i, Row& r) {
  static const Tx k[5] = { T_U_TEMP, T_U_SPEED, T_U_DIST, T_U_DEPTH, T_U_PRES };
  r.a.add(k[i]);
  r.b.add(i == 0 ? nTemp() : i == 1 ? nSpeed() : i == 2 ? nDist() : i == 3 ? nDepth() : nPres());
}
void Plotter::rowLimit(int i, Row& r) {
  r.a.add(i ? T_WIND_LIM : T_WAVE_LIM);
  if (i) r.b.fmt("%.0f %s", uSpeed(set_.maxWindKnots), nSpeed()); else r.b.fmt("%.1f m", set_.maxWaveM);
}
void Plotter::rowDevice(int i, Row& r) {
  switch (i) {
    case 0: r.a.add(T_VERSION); r.b.add(FIRMWARE_VERSION); break;
    case 1: r.a.add(T_FREE_MEM); r.b.fmt("%u KB", (unsigned)(host_->freeMemory() / 1024)); break;
    case 2: r.a.add(T_LAST_SYNC); if (gWx.has()) { int y, mo, d, h, mi; civil(gWx.pack().generated, y, mo, d, h, mi); r.b.fmt("%d %s %02d:%02d", d, monthNames()[mo - 1], h, mi); } else r.b.add(T_NEVER); break;
    case 3: r.a.add(T_WIFI_NAME); if (set_.wifiSsid[0]) r.b.add(set_.wifiSsid); else r.b.add("--"); break;
    case 4: r.a.add(T_BATTERY); if (batteryPct() < 0) r.b.add(T_NO_SENSOR); else r.b.fmt("%.1f V", sen_.batteryV); break;
    case 5: r.a.add("GPS"); if (!gps_.valid) r.b.add(everFix_ ? T_GPS_LOST : T_GPS_SEARCH); else r.b.fmt("%d  HDOP %.1f", gps_.satellites, gps_.hdop); break;
    case 6: r.a.add(T_COMPASS_SET); r.b.add(ms_ - cmpOkMs_ > 3000 ? T_NOT_FOUND : cmp_.calibrated ? T_READY : T_CAL_NEED); break;
    case 7: r.a.add("\xC2\xB7 OpenStreetMap"); r.b.add(T_MAP_DATA); break;
    case 8: r.a.add("\xC2\xB7 GEBCO"); r.b.add(T_U_DEPTH); break;
    default: r.a.add(T_NOT_OFFICIAL); break;
  }
}
void Plotter::optionKey(Key k) {
  const int step = k == K_UP ? -1 : k == K_DOWN ? 1 : 0;
  int16_t& cur = cur_[view_];
  const int n = view_ == V_OPTIONS ? 13 : view_ == V_SPOTSET ? spotRows() : view_ == V_LAYERS ? 10 : view_ == V_UNITS ? 5 : view_ == V_LIMITS ? 2 : view_ == V_DEVICE ? 10 : 1;
  if (edit_) {  // safety limits: Up = higher
    if (step && cur == 0) set_.maxWaveM = fminf(5, fmaxf(0.5f, roundf((set_.maxWaveM - step * 0.1f) * 10) / 10));
    if (step && cur == 1) set_.maxWindKnots = fminf(45, fmaxf(8, roundf(set_.maxWindKnots) - step));
    if (k == K_OK) edit_ = false;
    changed();
    return;
  }
  cur = (int16_t)((cur + step + n) % n);
  if (k != K_OK) return;
  switch (view_) {
    case V_OPTIONS:
      switch (cur) {
        case O_COLOUR: set_.theme = (uint8_t)((set_.theme + 1) % 4); autoAt_ = 0; updateAutoTheme(); changed(); break;
        case O_LANG: set_.marathi = !set_.marathi; changed(); break;
        case O_UNITS: open(V_UNITS); break;
        case O_LAYERS: open(V_LAYERS); break;
        case O_SPOTS: open(V_SPOTSET); break;
        case O_LIMITS: open(V_LIMITS); break;
        case O_HOME: open(V_HOME); break;
        case O_BORDERS: open(V_BORDERS); break;
        case O_ANCHOR: open(V_ANCHOR); break;
        case O_SYNC: open(V_SYNC); break;
        case O_COMPASS: open(V_COMPASS); break;
        case O_ALERTS: open(V_ALERTS); break;
        case O_DEVICE: open(V_DEVICE); break;
      }
      break;
    case V_SPOTSET: spotSetKey(cur); break;
    case V_LAYERS: { bool* b = layer(cur); if (b == &set_.showPfz) { open(V_SPOTSET); break; } *b = !*b; changed(); break; }
    case V_UNITS:
      if (cur == 0) set_.tempF = !set_.tempF;
      if (cur == 1) set_.speedKmh = !set_.speedKmh;
      if (cur == 2) set_.unitsNm = !set_.unitsNm;
      if (cur == 3) set_.depthUnit = (uint8_t)((set_.depthUnit + 1) % DU_COUNT);
      if (cur == 4) set_.pressMbar = !set_.pressMbar;
      changed();
      break;
    case V_LIMITS: edit_ = true; break;
    default: break;
  }
}

// ---------------------------------------------------------------- sync, compass, anchor
void Plotter::drawSync(Canvas& c) {
  const Theme& t = th();
  int y = top();
  const bool noWifi = !set_.wifiSsid[0];
  const bool fail = !sync_.active && syncFails_ > 0, good = !sync_.active && sync_.success;
  c.wrap(12, y + 14, 216, F18, t.ink, sync_.active ? T_SYNCING : noWifi ? T_NO_WIFI_SET : good ? T_SYNC_OK : fail ? T_SYNC_BAD : T_SYNC_HELP, AL_CENTER, 20, 3);
  c.rect(12, y + 67, 216, 10, t.track);
  c.rect(12, y + 67, 216 * (good ? 100 : sync_.active ? sync_.pct : 0) / 100, 10, good ? t.ok : t.sel);
  if (sync_.active && sync_.stage[0]) c.text(120, y + 86, F13, t.mute, Line().fmt("%s  %d%%", sync_.stage, sync_.pct), AL_CENTER, 220);
  else if (fail && syncErr_[0]) c.text(120, y + 86, F13, t.mute, syncErr_, AL_CENTER, 220);

  const SpotMeta& m = gMarineStore.meta;
  y += 103;
  auto row = [&](Tx a, const Line& b, bool warn = false) {
    if (warn) c.rect(0, y - 7, SCR_W, 15, t.warn);
    c.text(12, y, F13, warn ? t.warnInk : t.mute, a, AL_LEFT, 110);
    c.text(228, y, F15, warn ? t.warnInk : t.ink, b, AL_RIGHT, 212 - (int)fminf(110, Line(a).width(F13)));
    y += 16;
  };
  auto count = [](int n, int sent) { return sent > n ? Line().fmt("%d / %d", n, sent) : Line().fmt("%d", n); };  // "97 / 99": two were not usable
  Line last, free(T_NA), until;
  if (!m.synced) last.add(T_NEVER); else if (epoch_ && m.syncedAt) ageText(last, epoch_ > m.syncedAt ? epoch_ - m.syncedAt : 0); else last.add("--");
  uint32_t total = 0, used = 0;
  if (host_->storage(total, used)) free = Line().fmt("%u / %u KB", (unsigned)((total - used) / 1024), (unsigned)(total / 1024));
  const uint32_t end = predictionEnd(m.predictedAt);
  if (end) {
    int yr, mo, d, h, mi;
    civil(end - 1, yr, mo, d, h, mi);
    until.fmt("%d %s %d", d, monthNames()[mo - 1], yr);
  } else until.add(T_NA);
  row(T_WIFI_NAME, set_.wifiSsid[0] ? set_.wifiSsid : "--");
  row(T_LAST_SYNC, last);
  Line pk;
  if (!m.synced) pk.add(T_S_BUILTIN);
  else {
    pk.fmt("v%s", m.schema);
    if (m.generatedAt) { int yr, mo, d, h, mi; civil(m.generatedAt, yr, mo, d, h, mi); pk.fmt(", %d %s %02d:%02d", d, monthNames()[mo - 1], h, mi); }
  }
  row(T_S_PACKAGE, pk);
  row(T_S_CELLS, count(gMarineStore.cellCount, m.cellsSent));
  row(T_ZONE, count(gMarineStore.pfzCount, m.zonesSent));
  row(T_S_NAMED, count(gMarineStore.namedCount, 0));
  row(T_S_UNTIL, until);
  const bool old = predictionOld(epoch_);
  if (notSaved_) row(T_S_STATE, T_S_NOT_SAVED, true);
  else row(T_S_STATE, old ? T_S_OLD : T_S_FRESH, old);
  row(T_S_STORAGE, free);
}

void Plotter::wifiSaved(const char* ssid, const char* pass, const char* url) {
  snprintf(set_.wifiSsid, sizeof set_.wifiSsid, "%s", ssid);
  snprintf(set_.wifiPass, sizeof set_.wifiPass, "%s", pass);
  snprintf(set_.syncUrl, sizeof set_.syncUrl, "%s", url);
  host_->saveSettings(set_);
}

void Plotter::drawWifi(Canvas& c) {
  const Theme& t = th();
  const WifiSetup& w = host_->wifiState();
  int y = top() + 14;
  if (!w.active) { c.wrap(12, y + 90, 216, F18, t.ink, T_W_CLOSED, AL_CENTER, 22, 3); return; }
  c.text(12, y, F15, t.mute, T_W_JOIN, AL_LEFT, 218);
  c.round(8, y + 12, 224, 66, 6, t.card);
  c.text(120, y + 28, F24, t.ink, w.ap, AL_CENTER, 212);
  c.text(16, y + 60, F15, t.mute, T_W_PASS, AL_LEFT, 84);
  c.text(224, y + 60, F24, t.ink, w.pass, AL_RIGHT, 122);
  y += 98;
  c.text(12, y, F15, t.mute, T_W_OPEN, AL_LEFT, 218);
  c.round(8, y + 12, 224, 34, 6, t.card);
  c.text(120, y + 29, F24, t.ink, "192.168.4.1", AL_CENTER, 212);
  y += 66;
  c.text(12, y, F15, t.mute, T_W_DONE, AL_LEFT, 218);
  if (w.saved[0]) {
    c.round(8, y + 14, 224, 40, 6, t.ok);
    c.text(120, y + 25, F13, t.okInk, T_W_SAVED, AL_CENTER, 212);
    c.text(120, y + 42, F18, t.okInk, w.saved, AL_CENTER, 212);
  } else c.text(12, y + 32, F15, t.ink, Line(T_W_KNOWN).fmt(": %d", w.known), AL_LEFT, 218);
}

void Plotter::drawCompass(Canvas& c) {
  const Theme& t = th();
  const int y = top();
  float h;
  bool g;
  const bool fitted = ms_ - cmpOkMs_ < 3000, ok = headingOk(h, g) && fitted;
  const bool run = cmp_.calibrating;
  c.wrap(12, y + 20, 216, F18, t.ink, !fitted ? T_A_COMPASS : run ? T_CAL_RUN : calResult_ == 1 ? T_CAL_DONE : calResult_ == 2 ? T_CAL_BAD : T_CAL_HELP, AL_CENTER, 24, 2);
  const int cy = y + 138;
  if (run) {
    c.arc(120, cy, 62, 76, 0, 359, t.track);
    c.arc(120, cy, 62, 76, 0, 3.59f * cmp_.calProgressPct, t.sel);
    c.text(120, cy, F34, t.ink, Line().fmt("%d%%", cmp_.calProgressPct), AL_CENTER);
  } else {
    dial(c, 120, cy, 70, ok ? h : 0, 0, t.sel, false);
    c.text(120, cy, F34, ok ? t.ink : t.mute, ok ? Line().fmt("%03d\xC2\xB0", (int)lroundf(h) % 360) : Line("--"), AL_CENTER);
    c.text(120, y + 236, F15, t.mute, cmp_.calibrated ? T_READY : T_CAL_NEED, AL_CENTER, 220);
  }
}

void Plotter::drawAnchor(Canvas& c) {
  const Theme& t = th();
  const AnchorWatchState& a = gMarineFeatures.anchor();
  const int y = top(), cy = y + 92, R = 72;
  c.disc(120, cy, R, t.d50);
  c.ring(120, cy, R - 2, R + 2, a.dragging ? t.danger : a.active ? t.sel : t.line);
  // anchor symbol
  c.ring(120, cy - 14, 3, 5.5f, t.mute); c.line(120, cy - 9, 120, cy + 14, 3, t.mute); c.line(112, cy - 4, 128, cy - 4, 3, t.mute);
  c.arc(120, cy + 2, 11, 14, 100, 260, t.mute);
  if (a.active && gps_.valid) {
    const float q = NavMath::computeTrueBearingDeg(a.anchorLat, a.anchorLon, lat_, lon_) * 0.01745329f, k = fminf(R + 14, a.currentDistM / a.radiusM * R);
    drawBoat(c, 120 + sinf(q) * k, cy - cosf(q) * k, true);
  }
  const int yt = y + 190;
  if (a.dragging) c.rect(0, yt - 17, SCR_W, 34, t.crit);
  Line l;
  if (a.active && !gps_.valid) l.add(T_GPS_LOST);
  else if (a.dragging) l.add(T_ANCHOR_DRAG);
  else if (a.active) l.add(T_MOVED).fmt(" %.0f m", a.currentDistM);
  else l.add(T_ANCHOR_OFF);
  c.text(120, yt, F24, a.dragging ? t.critInk : t.ink, l, AL_CENTER, 228);
  c.text(120, yt + 30, F18, t.mute, Line(T_WARN_AT).fmt(" %.0f m", a.radiusM), AL_CENTER, 228);
}

// ---------------------------------------------------------------- alerts
void Plotter::rowAlert(int i, Row& r) {
  const SafetyAlertRecord* a = gSafetyGate.activeAt(i);
  if (!a) return;
  Tx t, d;
  alertTexts(a->code, everFix_, t, d);
  if (a->code == SGC_COMPASS_FAULT && a->severity == SG_INFO) { t = T_COMPASS; d = T_CAL_NEED; }
  r.a.add(t);
  r.sub.add(d);
  if (a->severity == SG_CRITICAL) r.b.add("!!"); else if (a->severity == SG_WARNING) r.b.add("!");
}
void Plotter::drawAlert(Canvas& c) {
  const Theme& t = th();
  const SafetyAlertRecord* a = nullptr;
  for (int i = 0; i < gSafetyGate.activeCount(); i++) if (gSafetyGate.activeAt(i)->code == alertCode_) a = gSafetyGate.activeAt(i);
  const bool crit = !a || a->severity == SG_CRITICAL;
  const Color f = crit ? t.critInk : t.warnInk;
  c.rect(0, 20, SCR_W, 266, crit ? t.crit : t.warn);
  static const int8_t tri[] = { 0, -22, 26, 22, -26, 22 }, in[] = { 0, -13, 18, 18, -18, 18 };
  c.shape(120, 52, 0, tri, 3, 1, f);
  c.shape(120, 52, 0, in, 3, 1, crit ? t.crit : t.warn);
  c.rect(118, 48, 4, 12, f); c.rect(118, 63, 4, 4, f);
  Tx ti, d;
  alertTexts(alertCode_, everFix_, ti, d);
  c.wrap(10, 98, 220, F24, f, ti, AL_CENTER, 28, 2);
  // the number behind it, and the limit it broke
  Line big, sub;
  float v;
  if (alertCode_ == SGC_HIGH_WAVE && wxv(WX_WAVE, v)) { big.fmt("%.1f m", v); sub.add(T_LIMIT).fmt(" %.1f m", set_.maxWaveM); }
  if (alertCode_ == SGC_HIGH_WIND && wxv(WX_WIND, v)) { big.fmt("%.0f %s", uSpeed(v), nSpeed()); sub.add(T_LIMIT).fmt(" %.0f %s", uSpeed(set_.maxWindKnots), nSpeed()); }
  if (alertCode_ == SGC_ANCHOR_DRAG) { big.fmt("%.0f m", gMarineFeatures.anchor().currentDistM); sub.add(T_WARN_AT).fmt(" %.0f m", gMarineFeatures.anchor().radiusM); }
  if (alertCode_ == SGC_LOW_BATTERY) big.fmt("%.1f V", sen_.batteryV);
  if (alertCode_ == SGC_OFFICIAL_WARN && gWx.has()) { sub.fmt("%.60s", gWx.pack().warnText); big.fmt("%.20s", gWx.pack().warnSource); }
  if (!big.empty()) c.text(120, 164, F34, f, big, AL_CENTER, 226);
  if (!sub.empty()) c.text(120, 192, F18, f, sub, AL_CENTER, 232);
  c.rect(12, 210, 216, 2, f);
  c.wrap(10, 228, 220, F18, f, d, AL_CENTER, 22, 2);
  if (gps_.valid && hasHome()) {
    char b[16];
    fDist(b, sizeof b, distTo(home()));
    c.text(120, 274, F15, f, Line(T_TO_HOME).fmt(": %s", b), AL_CENTER, 226);
  }
}

// ---------------------------------------------------------------- questions
void Plotter::drawConfirm(Canvas& c) {
  const Theme& t = th();
  const Tx q = confirm_ == CF_NEW_TRIP ? T_NEW_TRIP_Q : confirm_ == CF_DELETE ? T_DELETE_Q : confirm_ == CF_STOP ? T_STOP_Q : T_MOB_CLEAR_Q;
  c.wrap(14, 90, 212, F24, t.ink, q, AL_CENTER, 30, 4);
  if (confirm_ == CF_DELETE) c.text(120, 206, F18, t.mute, placeName(pick_), AL_CENTER, 212);
  if (confirm_ == CF_STOP && onTrip()) c.text(120, 206, F18, t.mute, placeName(tripPlace()), AL_CENTER, 212);
  c.round(20, 232, 200, 36, 6, t.sel);
  c.text(120, 250, F18, t.selInk, T_HOLD_YES, AL_CENTER, 190);
}
void Plotter::drawResume(Canvas& c) {
  const Theme& t = th();
  c.wrap(14, 62, 212, F24, t.ink, T_RESUME_Q, AL_CENTER, 30, 3);
  char b[16];
  fDist(b, sizeof b, (float)savedTrip_.distanceMeters);
  value(c, 120, 158, 200, b, T_TRIP, F34);
  if (savedRoute_.active()) c.text(120, 208, F18, t.ink, Line(T_TO_GO).add(": ").add(placeName(savedRoute_.target())), AL_CENTER, 220);
  c.text(120, 262, F13, t.mute, T_NO_NEW_TRIP, AL_CENTER, 230);
}

}  // namespace mui
