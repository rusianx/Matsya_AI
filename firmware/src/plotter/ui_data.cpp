// Data section: trip, speed, position, sensors, past trips. All of it measured on this boat.
#include "ui.h"
#include <math.h>

namespace mui {

// 12 V lead-acid, resting voltage. Only used when a battery sensor is fitted.
float Plotter::batteryPct() const {
  if (isnan(sen_.batteryV)) return -1;
  const float p = (sen_.batteryV - 11.6f) / (12.7f - 11.6f) * 100;
  return p < 0 ? 0 : p > 100 ? 100 : p;
}

void Plotter::speedLine(Canvas& c, int x, int y, int w, int h, float top, bool fill) {
  const Theme& t = th();
  float px = 0, py = 0;
  bool was = false;
  for (int i = 0; i < 60; i++) {
    if (spdHist_[i] == 255) { was = false; continue; }
    const float vx = x + i * (w - 1) / 59.0f, vy = y + h - fminf(1, uSpeed(spdHist_[i] / 10.0f) / top) * h;
    if (was && fill) { const float q[] = { px, py, vx, vy, vx, (float)(y + h), px, (float)(y + h) }; c.poly(q, 4, t.track); }
    if (was) c.line(px, py, vx, vy, 2.2f, t.gWave); else c.disc(vx, vy, 1.4f, t.gWave);
    px = vx; py = vy; was = true;
  }
}

void Plotter::drawData(Canvas& c) {
  const Theme& t = th();
  const TripStats& tr = gMarineFeatures.trip();
  const int y0 = top(), H = 286 - y0, hT = H > 250 ? 80 : 72, h = (H - hT - 6) / 3;
  const bool live = gps_.valid;
  char b[16];
  const int sel = cur_[V_DATA];
  auto card = [&](int i, int x, int y, int w, int hh) {
    if (i == sel) c.round(x - 3, y - 3, w + 6, hh + 6, 7, t.sel);
    c.round(x, y, w, hh, 5, t.card);
  };
  // this trip
  int y = y0 + 5;
  card(0, 5, y, 230, hT - 6);
  if (c.sees(y, hT)) {
    const char* u;
    fDist(b, sizeof b, (float)tr.distanceMeters, &u);
    c.rect(5, y + 5, 4, hT - 16, t.gTrip);
    c.text(16, y + 12, F15, t.mute, T_TRIP, AL_LEFT, 100);
    const int w = c.text(16, y + hT / 2 + 4, F34, t.ink, b);
    c.text(20 + w, y + hT / 2 + 8, F15, t.mute, u);
    struct { Tx l; Line v; } r[3] = { { T_TOTAL_TIME, Line() }, { T_AVG_SPD, Line().fmt("%.1f", uSpeed(tr.avgSogKnots)) }, { T_MAX_SPD, Line().fmt("%.1f", uSpeed(tr.maxSogKnots)) } };
    fDur(b, sizeof b, tr.totalSec);
    r[0].v.add(b);
    for (int i = 0; i < 3; i++) {
      c.text(122, y + 13 + i * 22, F13, t.mute, r[i].l, AL_LEFT, 78);
      c.text(227, y + 13 + i * 22, F18, t.ink, r[i].v, AL_RIGHT, 42);
    }
  }
  // speed
  y = y0 + hT + 5;
  card(1, 5, y, 230, h - 6);
  if (c.sees(y, h)) {
    c.rect(5, y + 5, 4, h - 16, t.gWave);
    c.text(16, y + 12, F15, t.mute, T_SPEED, AL_LEFT, 80);
    c.text(16, y + h / 2 + 8, F34, t.ink, live ? Line().fmt("%.1f", uSpeed(gps_.sogKnots)) : Line("--"));
    float tp = uSpeed(8);
    for (int i = 0; i < 60; i++) if (spdHist_[i] != 255) tp = fmaxf(tp, uSpeed(spdHist_[i] / 10.0f));
    speedLine(c, 104, y + 10, 122, h - 24, tp, true);
    c.rect(104, y + h - 14, 122, 1, t.mute);
  }
  // position, sensors
  y += h;
  card(2, 5, y, 112, h - 6);
  card(3, 123, y, 112, h - 6);
  if (c.sees(y, h)) {
    c.rect(5, y + 5, 4, h - 16, t.gTemp); c.rect(123, y + 5, 4, h - 16, t.gSky);
    c.text(16, y + 12, F15, t.mute, T_TO_HOME, AL_LEFT, 98);
    if (live && hasHome()) fDist(b, sizeof b, distTo(home()));
    c.text(16, y + h / 2 + 6, F24, t.ink, live && hasHome() ? Line(b) : Line("--"), AL_LEFT, 98);
    c.text(134, y + 12, F15, t.mute, T_SENSORS, AL_LEFT, 98);
    c.text(134, y + h / 2 + 6, F24, t.ink, live ? Line().fmt("%d ", gps_.satellites).add("GPS") : Line(T_NO_GPS), AL_LEFT, 98);
  }
  y += h;
  card(4, 5, y, 230, h - 6);
  if (c.sees(y, h)) {
    c.rect(5, y + 5, 4, h - 16, t.gCur);
    c.text(16, y + 12, F15, t.mute, T_HISTORY, AL_LEFT, 150);
    if (histN_) {
      Row r;
      rowHistory(0, r);
      c.text(16, y + h / 2 + 8, F18, t.ink, r.a, AL_LEFT, 110);
      c.text(227, y + h / 2 + 8, F18, t.ink, r.b, AL_RIGHT, 100);
    } else c.text(16, y + h / 2 + 8, F18, t.mute, T_NO_HISTORY, AL_LEFT, 210);
  }
}

void Plotter::rowHistory(int i, Row& r) {
  const TripRecord& h = hist_[i];
  char b[16];
  if (h.start) {
    int y, mo, d, hh, mi;
    civil(h.start, y, mo, d, hh, mi);
    r.a.fmt("%d %s, %02d:%02d", d, monthNames()[mo - 1], hh, mi);
  } else r.a.add(T_TRIP);
  fDist(b, sizeof b, h.metres);
  r.b.add(b);
  fDur(b, sizeof b, h.totalSec);
  r.sub.fmt("%s h, ", b).add(T_MAX_SPD).fmt(" %.1f %s", uSpeed(h.maxKt), nSpeed());
}

void Plotter::drawTrip(Canvas& c, int y) {
  const Theme& t = th();
  const TripStats& tr = gMarineFeatures.trip();
  char b[16], d[16];
  const char* u;
  fDist(b, sizeof b, (float)tr.distanceMeters, &u);
  const float k = tr.totalSec ? (float)tr.movingSec / tr.totalSec : 0;
  gauge(c, 120, y + 86, 76, k, t.gTrip);
  c.text(120, y + 54, F34, t.ink, b, AL_CENTER, 110);
  c.text(120, y + 78, F15, t.mute, u, AL_CENTER);
  c.text(120, y + 100, F15, t.mute, Line(T_MOVING).fmt(" %.0f%%", k * 100), AL_CENTER, 220);
  const int g = (286 - y - 118 - 14) / 3;
  const int r = y + 124;
  fDur(b, sizeof b, tr.totalSec); fDur(d, sizeof d, tr.movingSec);
  value(c, 62, r, 112, b, T_TOTAL_TIME, F18); value(c, 178, r, 112, d, T_MOVING, F18);
  value(c, 62, r + g, 112, Line().fmt("%.1f %s", uSpeed(tr.avgSogKnots), nSpeed()), T_AVG_SPD, F18);
  value(c, 178, r + g, 112, Line().fmt("%.1f %s", uSpeed(tr.maxSogKnots), nSpeed()), T_MAX_SPD, F18);
  if (tr.startEpoch) fClock(b, sizeof b, tr.startEpoch);
  value(c, 62, r + 2 * g, 112, tr.startEpoch ? Line(b) : Line("--"), T_STARTED, F18);
  c.text(178, r + 2 * g + 6, F13, t.mute, T_HOLD_NEW, AL_CENTER, 120);
}

void Plotter::drawSpeed(Canvas& c, int y) {
  const Theme& t = th();
  c.text(12, y + 22, F34, t.ink, gps_.valid ? Line().fmt("%.1f %s", uSpeed(gps_.sogKnots), nSpeed()) : Line("--"));
  c.text(230, y + 18, F15, t.mute, T_LAST_HOUR, AL_RIGHT, 90);
  float top = uSpeed(8), lo = 1e9f, hi = 0, sum = 0;
  int n = 0;
  for (int i = 0; i < 60; i++) if (spdHist_[i] != 255) { const float v = uSpeed(spdHist_[i] / 10.0f); lo = fminf(lo, v); hi = fmaxf(hi, v); sum += v; n++; }
  top = ceilf(fmaxf(top, hi) / 4) * 4;
  const int gy = y + 46, h = 130;
  for (int i = 0; i < 3; i++) {
    c.rect(36, gy + h - h * i / 2, 194, 1, i ? t.line : t.mute);
    c.text(31, gy + h - h * i / 2, F13, t.mute, Line().fmt("%.0f", top * i / 2), AL_RIGHT);
  }
  if (n) speedLine(c, 36, gy, 194, h, top, true);
  else c.text(133, gy + h / 2, F18, t.mute, gps_.valid ? T_NOW_WORD : T_NO_GPS, AL_CENTER, 180);
  if (epoch_) {
    char b[8];
    fClock(b, sizeof b, epoch_ - 3600); c.text(36, gy + h + 11, F13, t.mute, b);
    fClock(b, sizeof b, epoch_); c.text(230, gy + h + 11, F13, t.mute, b, AL_RIGHT);
  }
  value(c, 62, y + 214, 112, n ? Line().fmt("%.1f %s", sum / n, nSpeed()) : Line("--"), T_AVG_SPD, F18);
  value(c, 178, y + 214, 112, n ? Line().fmt("%.1f %s", hi, nSpeed()) : Line("--"), T_MAX_SPD, F18);
}

static void degMin(Line& l, double v, char pos, char neg) {
  const char s = v < 0 ? neg : pos;
  v = fabs(v);
  const int d = (int)v;
  l.fmt("%d\xC2\xB0 %06.3f' %c", d, (v - d) * 60, s);
}
void Plotter::drawPosition(Canvas& c, int y) {
  const Theme& t = th();
  const bool live = gps_.valid;
  char b[16];
  struct { Tx l; Line v; } r[8] = { { T_POSITION, Line() }, { T_POSITION, Line() }, { T_SATS, Line() }, { T_ACCURACY, Line() }, { T_ALTITUDE, Line() }, { T_DEPTH, Line() }, { T_TO_HOME, Line() }, { T_TO_DEST, Line() } };
  if (live) { degMin(r[0].v, lat_, 'N', 'S'); degMin(r[1].v, lon_, 'E', 'W'); } else { r[0].v.add(everFix_ ? T_GPS_LOST : T_GPS_SEARCH); r[1].v.add("--"); }
  r[2].v.fmt("%d", gps_.satellites);
  if (live && gps_.hdop < 50) r[3].v.fmt("~%.0f m (HDOP %.1f)", fmaxf(3, gps_.hdop * 3), gps_.hdop); else r[3].v.add("--");
  if (live && gps_.altitudeValid) r[4].v.fmt("%.0f m", gps_.altitudeM); else r[4].v.add("--");
  int lo, hi;
  if (live && chartDepthBand(lat_, lon_, lo, hi)) {
    if (hi) r[5].v.fmt("%.0f\xE2\x80\x93%.0f %s", uDepth(lo), uDepth(hi), nDepth()); else r[5].v.fmt(">%.0f %s", uDepth(lo), nDepth());
  } else r[5].v.add("--");
  if (!hasHome()) r[6].v.add(T_X_NOT_SET); else if (live) { fDist(b, sizeof b, distTo(home())); r[6].v.add(b); } else r[6].v.add("--");
  Place p;
  if (live && target(p)) { fDist(b, sizeof b, p.kind == PK_MOB ? distTo(p) : route_.totalM()); r[7].v.add(b); } else r[7].v.add("--");
  const int rh = (286 - y - 4) / 8;
  for (int i = 0; i < 8; i++) {
    const int yy = y + 2 + i * rh;
    if (i != 1) c.text(12, yy + rh / 2, F15, t.mute, r[i].l, AL_LEFT, 100);
    c.text(228, yy + rh / 2, F18, t.ink, r[i].v, AL_RIGHT, i == 1 ? 200 : i == 0 ? 132 : 120);
    if (i) c.rect(12, yy, 216, i == 1 ? 0 : 1, t.line);
  }
}

// Every sensor the device could have, and what is missing for the ones it does not.
void Plotter::drawSensors(Canvas& c, int y) {
  const Theme& t = th();
  const int rh = (286 - y - 2) / 7;
  float hd;
  bool g;
  const bool hok = headingOk(hd, g);
  for (int i = 0; i < 7; i++) {
    const int yy = y + i * rh;
    if (!c.sees(yy, rh)) continue;
    Line v, n;
    Tx l = T_SATELLITE;
    bool ok = true, fitted = true;
    switch (i) {
      case 0:
        ok = gps_.valid;
        if (ok) v.fmt("%d ", gps_.satellites).add(T_SATS); else v.add(everFix_ ? T_GPS_LOST : T_GPS_SEARCH);
        break;
      case 1:
        l = T_COMPASS;
        ok = ms_ - cmpOkMs_ < 3000;
        if (!ok) { v.add(T_NOT_FOUND); n.add(T_D_COMPASS); }
        else { v.fmt("%03d\xC2\xB0", (int)lroundf(hd) % 360); if (!cmp_.calibrated) n.add(T_CAL_NEED); }
        break;
      case 2: l = T_BATTERY; fitted = !isnan(sen_.batteryV); if (fitted) v.fmt("%.1f V", sen_.batteryV); else n.add(T_NEED_BATT); break;
      case 3: l = T_WATER_TEMP; fitted = !isnan(sen_.waterC); if (fitted) v.fmt("%.1f %s", uTemp(sen_.waterC), nTemp()); else n.add(T_NEED_TEMP); break;
      case 4: l = T_ENGINE_TEMP; fitted = !isnan(sen_.engineC); if (fitted) v.fmt("%.1f %s", uTemp(sen_.engineC), nTemp()); else n.add(T_NEED_TEMP); break;
      case 5: l = T_SOUNDER; fitted = false; n.add(T_NEED_SOUNDER); break;
      case 6: l = T_BAROMETER; fitted = false; n.add(T_NEED_BARO); break;
    }
    if (!fitted) v.add(T_NO_SENSOR);
    (void)hok;
    const int my = n.empty() ? yy + rh / 2 : yy + rh / 2 - 8;
    if (i) c.rect(12, yy, 216, 1, t.line);
    c.disc(16, my, 4, !fitted ? t.track : ok ? t.ok : t.warn);
    c.text(26, my, F15, t.ink, l, AL_LEFT, 92);
    c.text(228, my, fitted ? F18 : F13, fitted ? t.ink : t.mute, v, AL_RIGHT, 108);
    if (!n.empty()) c.text(26, yy + rh / 2 + 9, F13, t.mute, n, AL_LEFT, 204);
  }
}

void Plotter::drawDataDetail(Canvas& c) {
  const int y = top();
  switch (cur_[V_DATA]) {
    case 0: drawTrip(c, y); break;
    case 1: drawSpeed(c, y); break;
    case 2: drawPosition(c, y); break;
    case 3: drawSensors(c, y); break;
    default: {
      const Theme& t = th();
      if (!histN_) { c.text(120, 140, F18, t.mute, T_NO_HISTORY, AL_CENTER, 224); break; }
      const int from = cur_[V_DATA_DETAIL] ? 5 : 0;
      for (int i = from; i < histN_ && i < from + 5; i++) {
        Row r;
        rowHistory(i, r);
        const int yy = y + (i - from) * 46;
        c.text(12, yy + 15, F18, t.ink, r.a, AL_LEFT, 130);
        c.text(228, yy + 15, F18, t.ink, r.b, AL_RIGHT, 84);
        c.text(12, yy + 34, F13, t.mute, r.sub, AL_LEFT, 216);
        c.rect(12, yy + 45, 216, 1, t.line);
      }
    }
  }
}

}  // namespace mui
