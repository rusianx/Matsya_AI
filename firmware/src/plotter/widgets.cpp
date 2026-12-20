// Shared pieces: status bar, section toolbar, button labels, alert strip, lists, gauges, graphs.
#include "ui.h"
#include <math.h>

namespace mui {

static const int8_t kDrop[] = { 0, 7, -5, -1, -5, -4, -3, -7, 3, -7, 5, -4, 5, -1 };

// 22x22 icons centred on (x, y)
static void icon(Canvas& c, int k, int x, int y, Color f, Color bg) {
  switch (k) {
    case V_CHART:  // chart sheet with a route
      c.frame(x - 10, y - 8, 20, 16, 2, 1.6f, f);
      c.line(x - 6, y + 4, x - 1, y - 2, 1.8f, f);
      c.line(x - 1, y - 2, x + 2, y + 1, 1.8f, f);
      c.line(x + 2, y + 1, x + 6, y - 4, 1.8f, f);
      break;
    case V_STEER: {  // compass
      static const int8_t n[] = { 0, -7, 3, 0, 0, 7, -3, 0 };
      c.ring(x, y, 8.4f, 10, f);
      c.shape(x, y, 40, n, 4, 1, f);
      break;
    }
    case V_WX:  // cloud and sun
      c.ring(x + 4, y - 4, 3.4f, 5, f);
      c.disc(x - 4, y + 3, 5.8f, bg); c.disc(x + 2, y + 1, 6.8f, bg);
      c.disc(x - 4, y + 3, 4.6f, f); c.disc(x + 2, y + 1, 5.6f, f); c.disc(x + 7, y + 4, 3.6f, f);
      c.rect(x - 4, y + 3, 11, 5, f);
      break;
    case V_DATA:  // bars
      c.rect(x - 9, y + 1, 4, 8, f); c.rect(x - 2, y - 8, 4, 17, f); c.rect(x + 5, y - 3, 4, 12, f);
      break;
    case V_PLACES:  // pin
      c.shape(x, y + 1, 0, kDrop, 7, 1.35f, f);
      c.disc(x, y - 3, 2.6f, bg);
      break;
    case V_OPTIONS:  // sliders
      for (int i = 0; i < 3; i++) {
        c.rect(x - 9, y - 7 + i * 7, 18, 2, f);
        c.disc(x + (i == 1 ? 4 : -4), y - 6 + i * 7, 3.2f, f);
      }
      break;
  }
}

static Tx viewTitle(View v, int wx, int data, int confirm) {
  static const Tx g[G_COUNT] = { T_TEMP, T_WIND, T_WAVES, T_SWELL, T_CURRENT, T_SKY };
  static const Tx d[DATA_PAGES] = { T_TRIP, T_SPEED, T_POSITION, T_SENSORS, T_HISTORY };
  switch (v) {
    case V_CONFIRM: return confirm == CF_NEW_TRIP ? T_NEW_TRIP : confirm == CF_DELETE ? T_DELETE : confirm == CF_STOP ? T_STOP_ROUTE : T_MOB_SHORT;
    case V_PAN: case V_SPOTS: return T_EXPLORE;
    case V_CHART_MENU: return T_MENU;
    case V_CHECK: return T_ROUTE;
    case V_SPOT: case V_SPOTSET: return T_SPOTS;
    case V_LAYERS: return T_LAYERS;
    case V_UNITS: return T_UNITS;
    case V_LIMITS: return T_LIMITS;
    case V_DEVICE: return T_DEVICE;
    case V_SYNC: return T_SYNC;
    case V_WIFI: return T_W_TITLE;
    case V_COMPASS: return T_COMPASS;
    case V_ANCHOR: return T_ANCHOR;
    case V_ALERTS: case V_ALERT: return T_ALERTS;
    case V_MOB: return T_MOB_SHORT;
    case V_RESUME: return T_RESUME_T;
    case V_EXP_MENU: return T_X_MENU;
    case V_HOME: return T_X_HOME;
    case V_BORDERS: case V_BORDER: return T_B_TITLE;
    case V_BLOG: return T_B_LOG;
    case V_WX_DETAIL: return g[wx];
    case V_DATA_DETAIL: return d[data];
    default: return T_WAYPOINTS;
  }
}

void Plotter::status(Canvas& c) {
  if (!c.sees(0, 20)) return;
  const Theme& t = th();
  c.rect(0, 0, SCR_W, 20, t.bar);
  int left;
  if (view_ < V_ROOTS || view_ == V_EXP) {
    char b[8] = "--:--";
    if (epoch_) fClock(b, sizeof b, epoch_);
    left = 6 + c.text(6, 10, F18, t.barInk, b);
  } else left = 6 + c.text(6, 10, F15, t.barInk, view_ == V_CHECK && isHome(pick_) ? T_X_RETURN_Q : viewTitle(view_, cur_[V_WX], cur_[V_DATA], confirm_), AL_LEFT, demo_ ? 78 : 108);
  if (demo_) {
    const int x = left + 6;
    c.round(x, 2, 38, 16, 4, t.warn);
    c.text(x + 19, 10, F13, t.warnInk, T_DEMO, AL_CENTER, 36);
  }

  // battery: only ever filled from a real sensor
  const float bp = batteryPct();
  c.frame(212, 5, 20, 11, 2, 1.4f, bp < 0 ? t.barDim : t.barInk);
  c.rect(232, 8, 2, 5, bp < 0 ? t.barDim : t.barInk);
  if (bp < 0) c.text(222, 10, F13, t.barDim, "\xE2\x80\x93", AL_CENTER);
  else c.rect(215, 8, (int)(14 * bp / 100 + 0.5f), 5, bp < 20 ? t.danger : t.barInk);

  // age of the weather data
  Line a;
  const bool old = wxOld();
  if (!gWx.has()) a.add("\xE2\x80\x93");
  else if (!epoch_) a.add("?");
  else {
    const uint32_t h = gWx.ageSec(epoch_) / 3600;
    if (h < 48) a.fmt("%uh", (unsigned)h); else a.fmt("%ud", (unsigned)(h / 24));
  }
  const int aw = c.text(206, 10, F13, old ? t.barDim : t.barInk, a, AL_RIGHT);
  const int wx = 206 - aw - 12;
  c.disc(wx - 2, 12, 3.4f, old ? t.barDim : t.barInk); c.disc(wx + 3, 10, 4.2f, old ? t.barDim : t.barInk); c.rect(wx - 2, 11, 9, 4, old ? t.barDim : t.barInk);
  if (old) c.line(wx - 6, 17, wx + 9, 3, 1.8f, t.danger);

  // GPS bars and satellites
  const int gx = wx - 34, bars = !gps_.valid ? 0 : gps_.satellites >= 8 ? 4 : gps_.satellites >= 6 ? 3 : gps_.satellites >= 4 ? 2 : 1;
  for (int i = 0; i < 4; i++) c.rect(gx + i * 4, 13 - i * 3, 3, 3 + i * 3, i < bars ? t.barInk : t.barDim);
  if (!gps_.valid) { c.line(gx - 1, 4, gx + 16, 16, 2, t.danger); c.line(gx + 16, 4, gx - 1, 16, 2, t.danger); }

  // seen but still active alerts
  int n = 0;
  for (int i = 0; i < gSafetyGate.activeCount(); i++) if (gSafetyGate.activeAt(i)->severity >= SG_WARNING && gSafetyGate.activeAt(i)->acknowledged) n++;
  if (n && view_ != V_ALERT) {
    static const int8_t tri[] = { 0, -8, 9, 7, -9, 7 };
    c.shape(gx - 16, 11, 0, tri, 3, 1, t.warn);
    c.text(gx - 16, 12, F13, t.warnInk, Line().fmt("%d", n), AL_CENTER);
  }
}

void Plotter::toolbar(Canvas& c) {
  if (!c.sees(286, 34)) return;
  static const Tx k[V_ROOTS] = { T_CHART, T_STEER, T_WEATHER, T_DATA, T_WAYPOINTS, T_OPTIONS };
  const Theme& t = th();
  c.rect(0, 286, SCR_W, 34, t.bar);
  // the open section is wide enough to carry its name in a readable size
  const int wide = 95, w = (SCR_W - wide) / (V_ROOTS - 1);
  int x = 0;
  for (int i = 0; i < V_ROOTS; i++) {
    const bool on = i == view_;
    const int cw = on ? wide : w;
    if (on) {
      c.round(x + 1, 288, cw - 2, 30, 4, t.sel);
      icon(c, i, x + 16, 303, t.selInk, t.sel);
      c.text(x + 31, 303, F15, t.selInk, k[i], AL_LEFT, cw - 34);
    } else icon(c, i, x + cw / 2, 303, t.barInk, t.bar);
    x += cw;
  }
}

// What the four buttons do right now, in the same left-to-right order as the buttons.
void Plotter::keys(Canvas& c, const Line& up, const Line& dn, const Line& ok, const Line& page) {
  if (!c.sees(286, 34)) return;
  const Theme& t = th();
  const Line* l[4] = { &up, &dn, &ok, &page };
  c.rect(0, 286, SCR_W, 34, t.bar);
  for (int i = 0; i < 4; i++) {
    const int x = i * 60;
    if (l[i]->empty()) { c.rect(x + 25, 302, 10, 2, t.barDim); continue; }
    const bool dn2 = btn_ >> i & 1;
    if (i == 2 || dn2) c.round(x + 2, 288, 56, 30, 4, dn2 ? t.barDim : t.sel);
    c.text(x + 30, 303, F18, i == 2 && !dn2 ? t.selInk : t.barInk, *l[i], AL_CENTER, 54);
  }
}

void Plotter::band(Canvas& c) {
  const Theme& t = th();
  if (mobPct_ && view_ != V_MOB) {  // both zoom buttons are being held: show what is about to happen
    c.rect(0, 20, SCR_W, 34, t.crit);
    c.rect(0, 49, SCR_W * mobPct_ / 100, 5, t.critInk);
    c.text(120, 34, F18, t.critInk, T_MOB, AL_CENTER, 230);
    return;
  }
  if (!bandOn()) return;
  const SafetyAlertRecord* a = bandAlert();
  const bool crit = a->severity == SG_CRITICAL;
  const Color f = crit ? t.critInk : t.warnInk;
  Tx ti, ac;
  alertTexts(a->code, everFix_, ti, ac);
  c.rect(0, 20, SCR_W, 26, crit ? t.crit : t.warn);
  Line l(ti);
  if (a->code == SGC_LIMIT_NEAR || a->code == SGC_ZONE_NEAR) {
    const int i = limitOf(a->code);
    char b[16];
    if (i >= 0 && gps_.valid) { fDist(b, sizeof b, watch_.at(i).dist); l.add(" ").add(b); }
  }
  if (a->code == SGC_MOB_ACTIVE) {
    Place p;
    char b[16];
    if (target(p) && gps_.valid) { fDist(b, sizeof b, distTo(p)); l.add(" ").add(b); }
  }
  if (a->code == SGC_LAND_AHEAD || a->code == SGC_ROCK_AHEAD) {
    char b[16];
    fDist(b, sizeof b, a->code == SGC_LAND_AHEAD ? landAhead_ : rockAhead_);
    l.add(" ").add(b);
  }
  // on a question, OK answers the question, so do not offer it for the alert
  if (a->acknowledged || a->code == SGC_MOB_ACTIVE || view_ == V_RESUME || view_ == V_CONFIRM) { c.text(120, 33, F18, f, l, AL_CENTER, 230); return; }
  c.text(8, 33, F18, f, l, AL_LEFT, 176);
  c.frame(190, 23, 46, 20, 4, 1.5f, f);
  c.text(213, 33, F13, f, Line("OK"), AL_CENTER);
}

void Plotter::toastBox(Canvas& c) {
  if ((int32_t)(toastUntil_ - ms_) <= 0 || view_ == V_ALERT) return;
  const Theme& t = th();
  const Color b = toastKind_ == 1 ? t.ok : toastKind_ == 2 ? t.warn : t.bar, f = toastKind_ == 1 ? t.okInk : toastKind_ == 2 ? t.warnInk : t.barInk;
  c.round(10, 246, 220, 34, 6, f);
  c.round(12, 248, 216, 30, 5, b);
  c.text(120, 263, F18, f, toastText_, AL_CENTER, 206);
}

void Plotter::list(Canvas& c, int y0, int count, int sel, int rh, RowFn fn) {
  const Theme& t = th();
  const int fit = (286 - y0) / rh, st = count <= fit ? 0 : (int)fmaxf(0, fminf(sel - fit + 2, count - fit));
  for (int i = st; i < count && i < st + fit; i++) {
    const int y = y0 + (i - st) * rh;
    if (!c.sees(y, rh)) continue;
    Row r;
    (this->*fn)(i, r);
    const bool on = i == sel;
    const Color f = on ? t.selInk : t.ink, m = on ? t.selInk : t.mute;
    if (on) c.rect(0, y, SCR_W, rh, t.sel); else c.rect(10, y + rh - 1, 220, 1, t.line);
    if (on && edit_) c.frame(120, y + 5, 112, rh - 10, 5, 2, f);
    int x = 12;
    if (r.brg >= 0) {
      static const int8_t a[] = { 0, -11, 8, 9, 0, 4, -8, 9 };
      c.shape(20, y + rh / 2, r.brg, a, 4, 1, f);
      x = 38;
    }
    const int my = r.sub.empty() ? y + rh / 2 : y + rh / 2 - 9;
    int right = 230;
    if (r.more) { c.line(224, y + rh / 2 - 5, 229, y + rh / 2, 2, m); c.line(229, y + rh / 2, 224, y + rh / 2 + 5, 2, m); right = 218; }
    int bw = 0;
    if (!r.b.empty()) bw = c.text(right, my, F18, on && edit_ ? f : m, r.b, AL_RIGHT, 118) + 8;
    c.text(x, my, F18, f, r.a, AL_LEFT, right - bw - x);
    if (!r.sub.empty()) c.text(x, y + rh / 2 + 10, F15, m, r.sub, AL_LEFT, right - x);
  }
  if (count > fit) {
    const int h = fit * rh, bar = h * fit / count;
    c.rect(236, y0, 4, h, t.track);
    c.rect(236, y0 + (h - bar) * st / (count - fit), 4, bar, t.mute);
  }
}

void Plotter::value(Canvas& c, int x, int y, int w, const Line& v, const Line& label, FontId f) {
  c.text(x, y, f, th().ink, v, AL_CENTER, w - 4);
  c.text(x, y + kFonts[f].cap / 2 + 12, F13, th().mute, label, AL_CENTER, w - 4);
}

// Half-circle gauge, 0..1 over 180 degrees
void Plotter::gauge(Canvas& c, int cx, int cy, int r, float k, Color col) {
  if (k < 0) k = 0;
  if (k > 1) k = 1;
  c.arc(cx, cy, r - 14, r, -90, 90, th().track);
  c.arc(cx, cy, r - 14, r, -90, -90 + 180 * k, col);
}

void Plotter::arrow(Canvas& c, int cx, int cy, float deg, float k, Color col) {
  static const int8_t a[] = { 0, -46, 30, 8, 11, 3, 11, 40, -11, 40, -11, 3, -30, 8 };
  c.shape(cx, cy, deg, a, 7, k, col);
}

void Plotter::dial(Canvas& c, int cx, int cy, int r, float up, float ar, Color col, bool show) {
  if (!c.sees(cy - r - 10, 2 * r + 20)) return;
  static const Tx k[4] = { T_N, T_E, T_S, T_W };
  const Theme& t = th();
  c.ring(cx, cy, r - 1.5f, r + 1.5f, t.line);
  for (int d = 0; d < 360; d += 30) {
    const float a = (d - up) * 0.01745329f, s = sinf(a), q = -cosf(a);
    if (d % 90) c.line(cx + s * (r - 7), cy + q * (r - 7), cx + s * r, cy + q * r, 2, t.mute);
    else {
      c.disc(cx + s * r, cy + q * r, 9.5f, d ? t.bg : t.ink);
      c.text((int)lroundf(cx + s * r), (int)lroundf(cy + q * r), F15, d ? t.mute : t.bg, k[d / 90], AL_CENTER);
    }
  }
  if (show) arrow(c, cx, cy, ar - up, (r - 12) / 46.0f, col);
}

// 24 hourly values. Missing hours are left as gaps.
void Plotter::graph(Canvas& c, int y, int h, const Series* s, int ns, float limit, int dec, uint32_t t0, bool bars, float minSpan) {
  const Theme& t = th();
  if (!c.sees(y, h + 22)) return;
  float lo = 1e9f, hi = -1e9f;
  int seen = 0;
  for (int k = 0; k < ns; k++) for (int i = 0; i < 24; i++) if (s[k].ok[i]) { lo = fminf(lo, s[k].v[i]); hi = fmaxf(hi, s[k].v[i]); seen++; }
  if (!seen) { c.text(120, y + h / 2, F18, t.mute, T_NA, AL_CENTER, 210); return; }
  if (limit > 0) hi = fmaxf(hi, limit * 1.1f);
  if (bars) lo = 0;
  if (hi - lo < minSpan) { const float m = (hi + lo) / 2; if (bars) hi = minSpan; else { lo = m - minSpan / 2; hi = m + minSpan / 2; } }
  if (!bars) { const float p = (hi - lo) * 0.08f; lo -= p; hi += p; }
  const int x0 = 38, w = 192;
  for (int i = 0; i < 3; i++) {
    const int gy = y + h - h * i / 2;
    c.rect(x0, gy, w, 1, i ? t.line : t.mute);
    c.text(x0 - 4, gy, F13, t.mute, Line().fmt("%.*f", dec, lo + (hi - lo) * i / 2), AL_RIGHT);
  }
  for (int k = 0; k < ns; k++) {
    float px = 0, py = 0;
    bool was = false;
    for (int i = 0; i < 24; i++) {
      if (!s[k].ok[i]) { was = false; continue; }
      const float v = s[k].v[i], vy = y + h - (v - lo) / (hi - lo) * h, vx = x0 + 4 + i * 8;
      if (bars) {
        const int bh = (int)fmaxf(2, y + h - vy);
        c.rect((int)vx - 3, y + h - bh, 6, bh, limit > 0 ? levelColor(v, limit, s[k].col) : s[k].col);
      } else {
        if (k) c.disc(vx, vy, 2.2f, s[k].col);  // second line is dotted, so colour is not the only difference
        else if (was) c.line(px, py, vx, vy, 2.4f, s[k].col);
        else c.disc(vx, vy, 1.6f, s[k].col);
        px = vx; py = vy; was = true;
      }
    }
  }
  if (limit > 0) { const float ly = y + h - (limit - lo) / (hi - lo) * h; c.dash(x0, ly, x0 + w, ly, 2, 6, 4, t.ink); }
  for (int i = 0; i < 24; i += 6) {
    char b[8];
    fClock(b, sizeof b, t0 + i * 3600);
    c.text(x0 + 4 + i * 8, y + h + 11, F13, t.mute, b, i ? AL_CENTER : AL_LEFT);
  }
}

}  // namespace mui
