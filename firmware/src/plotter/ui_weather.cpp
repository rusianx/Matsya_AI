// Weather section: six cards, each opening a page with gauges, readings and hourly graphs.
// Every value comes from the synced pack (forecast or past model hours), a fitted sensor, or a
// calculation, and each page says which. A missing value is shown as missing.
#include "ui.h"
#include <math.h>

namespace mui {

static const char* kDeg = "\xC2\xB0";
static Tx cardinal(float deg) {
  static const Tx k[8] = { T_N, T_NE, T_E, T_SE, T_S, T_SW, T_W, T_NW };
  return k[(int)((deg + 22.5f) / 45) & 7];
}
static Tx districtName(int i) {
  static const Tx k[WX_DISTRICTS] = { T_D_PALGHAR, T_D_MUMBAI, T_D_RAIGAD, T_D_RATNAGIRI, T_D_SINDHUDURG };
  return k[i];
}

Color Plotter::levelColor(float v, float lim, Color base) const { return v >= lim ? th().crit : v >= lim * 0.75f ? th().warn : base; }
Tx Plotter::levelText(bool ok, float v, float lim) const {
  if (!ok || wxOld()) return T_NOT_CHECKED;  // old or missing data is never called safe
  return v >= lim ? T_ABOVE : v >= lim * 0.75f ? T_NEAR : T_WITHIN;
}
float Plotter::wxConv(WxVar v, float x) const {
  switch (v) {
    case WX_AIR: case WX_SST: return uTemp(x);
    case WX_WIND: case WX_GUST: case WX_CUR: return uSpeed(x);
    default: return x;
  }
}
Line Plotter::wxText(WxVar v, int dec, const char* unit) const {
  float x;
  Line l;
  if (!wxv(v, x)) return l.add(T_NA);
  return l.fmt("%.*f%s", dec, wxConv(v, x), unit);
}

// "Forecast 14:00, synced 3 h ago" - source, time and age of everything above it
void Plotter::wxFooter(Canvas& c, int y) {
  const Theme& t = th();
  if (!c.sees(y - 10, 20)) return;
  const bool old = wxOld();
  Line l;
  if (!gWx.has()) l.add(T_NO_DATA);
  else if (!epoch_) {  // the time is unknown, so say which hour these values belong to
    char b[8];
    fClock(b, sizeof b, wxTime() / 3600 * 3600);
    l.add(T_WX_NO_CLOCK).add(": ");
    int yr, mo, d, h, mi;
    civil(wxTime(), yr, mo, d, h, mi);
    l.fmt("%d %s, %s", d, monthNames()[mo - 1], b);
  }
  else {
    if (old) l.add(T_SRC_OLD).add(": ");
    char b[8];
    fClock(b, sizeof b, epoch_ / 3600 * 3600);
    l.add(T_SRC_FORECAST).fmt(" %s, ", b).add(T_UPDATED).add(" ");
    ageText(l, gWx.ageSec(epoch_));
  }
  c.rect(0, y - 10, SCR_W, 20, old ? t.warn : t.card);
  c.text(120, y, F13, old ? t.warnInk : t.mute, l, AL_CENTER, 234);
}

void Plotter::drawWx(Canvas& c) {
  const Theme& t = th();
  int y = top();
  // official warning first
  const WarnLevel w = gWx.warning(epoch_);
  const Color wb = w == WARN_SEVERE ? t.crit : w == WARN_CAUTION || w == WARN_UNKNOWN ? t.warn : t.card, wf = w == WARN_SEVERE ? t.critInk : w == WARN_NONE ? t.ink : t.warnInk;
  c.rect(0, y, SCR_W, 22, wb);
  Line wl(w == WARN_UNKNOWN ? T_WARN_UNKNOWN : w == WARN_NONE ? T_WARN_NONE : T_A_OFFICIAL);
  if (w == WARN_NONE && gWx.has()) wl.add(" \xC2\xB7 ").add(districtName(gWx.district()));
  c.text(120, y + 11, F15, wf, wl, AL_CENTER, 232);
  y += 22;

  static const Tx name[G_COUNT] = { T_TEMP, T_WIND, T_WAVES, T_SWELL, T_CURRENT, T_SKY };
  const Color col[G_COUNT] = { t.gTemp, t.gWind, t.gWave, t.gSwell, t.gCur, t.gSky };
  const int h = (266 - y) / 3;
  for (int i = 0; i < G_COUNT; i++) {
    const int x = 4 + i % 2 * 117, cy = y + i / 2 * h + 3, ch = h - 4;
    if (!c.sees(cy - 2, ch + 4)) continue;
    const bool on = i == cur_[V_WX];
    if (on) c.round(x - 3, cy - 3, 121, ch + 6, 7, t.sel);
    c.round(x, cy, 115, ch, 5, t.card);
    c.rect(x, cy + 5, 4, ch - 10, col[i]);
    c.text(x + 10, cy + 12, F15, t.mute, name[i], AL_LEFT, 100);
    Line v, s;
    float a, b;
    bool ok = false;
    switch (i) {
      case G_TEMP:
        ok = wxv(WX_AIR, a); if (ok) v.fmt("%.0f%s", uTemp(a), nTemp());
        s.add(T_SEA_TEMP).add(" "); if (wxv(WX_SST, b)) s.fmt("%.0f%s", uTemp(b), kDeg); else s.add("--");
        break;
      case G_WIND:
        ok = wxv(WX_WIND, a); if (ok) v.fmt("%.0f %s", uSpeed(a), nSpeed());
        s.add(T_GUSTS).add(" "); if (wxv(WX_GUST, b)) s.fmt("%.0f", uSpeed(b)); else s.add("--");
        if (wxv(WX_WDIR, b)) s.add("  ").add(cardinal(b));
        break;
      case G_WAVE:
        ok = wxv(WX_WAVE, a); if (ok) v.fmt("%.1f m", a);
        if (ok) s.add(seaStateText(a)); else s.add("--");
        break;
      case G_SWELL:
        ok = wxv(WX_SWH, a); if (ok) v.fmt("%.1f m", a);
        if (wxv(WX_SWP, b)) s.fmt("%.0f s  ", b); else s.add("--  ");
        if (wxv(WX_SWD, b)) s.add(cardinal(b));
        break;
      case G_CURRENT:
        ok = wxv(WX_CUR, a); if (ok) v.fmt("%.1f %s", uSpeed(a), nSpeed());
        if (wxv(WX_CURD, b)) s.add(T_TOWARDS).add(" ").add(cardinal(b)); else s.add("--");
        break;
      default:
        ok = wxv(WX_CODE, a); if (ok) v.add(wxCodeText((int)a));
        if (wxv(WX_PRES, b)) s.fmt("%.0f %s", b, nPres()); else s.add("--");
        break;
    }
    if (!ok) v = Line(T_NA);
    Color vc = ok && !wxOld() ? t.ink : t.mute;
    if (ok && !wxOld() && i == G_WIND && a >= set_.maxWindKnots) vc = t.danger;
    if (ok && !wxOld() && i == G_WAVE && a >= set_.maxWaveM) vc = t.danger;
    c.text(x + 10, cy + ch / 2 + 3, F24, vc, v, AL_LEFT, 101);
    c.text(x + 10, cy + ch - 11, F13, t.mute, s, AL_LEFT, 101);
  }
  wxFooter(c, 276);
}

void Plotter::tempCard(Canvas& c, int y, int h, Tx name, bool ok, float v, const Line& src, bool old) {
  const Theme& t = th();
  if (!c.sees(y, h)) return;
  c.round(5, y, 230, h - 4, 5, t.card);
  c.rect(5, y + 5, 4, h - 14, ok && !old ? t.gTemp : t.track);
  c.text(16, y + 12, F15, t.ink, name, AL_LEFT, 120);
  c.text(16, y + h - 15, F13, t.mute, src, AL_LEFT, ok ? 136 : 208);
  if (ok) c.text(226, y + (h - 4) / 2, F24, old ? t.mute : t.ink, Line().fmt("%.1f %s", uTemp(v), nTemp()), AL_RIGHT, 84);
  else c.text(226, y + 12, F15, t.mute, T_NA, AL_RIGHT, 84);
}

void Plotter::wxGraph(Canvas& c, int g, int y) {
  const Theme& t = th();
  static const WxVar var[G_COUNT] = { WX_AIR, WX_WIND, WX_WAVE, WX_SWH, WX_LEVEL, WX_PRES };
  const bool past = wxMode_ == 2;
  static Series s[2];
  const uint32_t t0 = wxTime() / 3600 * 3600 - (past ? 23 * 3600 : 0);
  const int ns = g == G_TEMP ? 2 : 1;
  for (int k = 0; k < ns; k++) {
    const WxVar v = k ? WX_SST : var[g];
    for (int i = 0; i < 24; i++) {
      float x = 0;
      s[k].ok[i] = t0 && gWx.at(v, t0 + i * 3600, x);
      s[k].v[i] = wxConv(v, x);
    }
  }
  s[0].col = g == G_TEMP ? t.gSky : g == G_WIND ? t.gWind : g == G_WAVE ? t.gWave : g == G_SWELL ? t.gSwell : g == G_CURRENT ? t.gCur : t.gSky;
  s[1].col = t.gTemp;
  static const Tx what[G_COUNT] = { T_TEMP, T_WIND, T_WAVES, T_SWELL, T_SEA_LEVEL, T_PRESSURE };
  const char* unit = g == G_TEMP ? nTemp() : g == G_WIND ? nSpeed() : g == G_SKY ? nPres() : "m";
  c.text(10, y + 12, F18, t.ink, Line(what[g]).fmt(" %s", unit), AL_LEFT, 120);
  c.text(230, y + 12, F15, t.mute, past ? T_PAST24 : T_NEXT24, AL_RIGHT, 110);
  const float lim = g == G_WIND ? uSpeed(set_.maxWindKnots) : g == G_WAVE ? set_.maxWaveM : 0;
  const int dec = g == G_WAVE || g == G_SWELL || g == G_CURRENT ? 1 : 0;
  const bool bars = g == G_WIND || g == G_WAVE || g == G_SWELL;
  const float span = g == G_TEMP ? 6 : g == G_WIND ? uSpeed(10) : g == G_SKY ? 8 : 1;
  graph(c, y + 32, 110, s, ns, lim, dec, t0, bars, span);
  const int ly = y + 168;
  if (ns == 2) {
    c.rect(16, ly - 1, 14, 3, s[0].col); c.text(34, ly, F15, t.ink, T_AIR_TEMP);
    for (int i = 0; i < 3; i++) c.disc(97 + i * 6, ly, 2.2f, s[1].col); c.text(114, ly, F15, t.ink, T_SEA_TEMP, AL_LEFT, 116);
  } else if (lim > 0) {
    c.dash(16, ly, 36, ly, 2, 6, 4, t.ink);
    c.text(42, ly, F15, t.ink, Line(T_LIMIT).fmt(" %.*f %s", dec, lim, unit), AL_LEFT, 186);
  } else if (g == G_CURRENT) c.text(120, ly, F13, t.mute, T_TIDE_NOTE, AL_CENTER, 226);
  // low, average, high of what is drawn
  float lo = 1e9f, hi = -1e9f, sum = 0;
  int n = 0;
  for (int i = 0; i < 24; i++) if (s[0].ok[i]) { lo = fminf(lo, s[0].v[i]); hi = fmaxf(hi, s[0].v[i]); sum += s[0].v[i]; n++; }
  if (n >= 12) {
    c.text(60, ly + 24, F13, t.mute, T_AVG24, AL_CENTER, 112);
    c.text(60, ly + 42, F18, t.ink, Line().fmt("%.*f", dec, sum / n), AL_CENTER);
    c.text(180, ly + 24, F13, t.mute, T_MAX24, AL_CENTER, 112);
    c.text(180, ly + 42, F18, t.ink, Line().fmt("%.*f", dec, hi), AL_CENTER);
  }
}

void Plotter::drawWxDetail(Canvas& c) {
  const Theme& t = th();
  const int y = top(), g = cur_[V_WX];
  if (wxMode_) { wxGraph(c, g, y); wxFooter(c, 276); return; }
  float a, b;
  const uint32_t now = wxTime();
  auto two = [&](int yy, const Line& v1, Tx l1, const Line& v2, Tx l2) { value(c, 62, yy, 112, v1, l1, F18); value(c, 178, yy, 112, v2, l2, F18); };
  auto trend = [&](WxVar v, float eps) -> Line {  // now against three hours from now
    float p, q;
    if (!now || !gWx.at(v, now, p) || !gWx.at(v, now + 3 * 3600, q)) return Line(T_NA);
    return Line(q - p > eps ? T_RISING : p - q > eps ? T_FALLING : T_STEADY);
  };
  auto stat = [&](WxVar v, bool hi, int dec, const char* u) -> Line {
    const WxStat s = now ? gWx.stat(v, now, 0, 24) : WxStat();
    return s.ok ? Line().fmt("%.*f%s", dec, wxConv(v, hi ? s.hi : s.avg), u) : Line(T_NA);
  };

  if (g == G_TEMP) {
    const int h = (266 - y) / 5;
    const bool old = wxOld();
    char tm[8] = "";
    if (now) fClock(tm, sizeof tm, now / 3600 * 3600);
    const Line fc = Line(T_SRC_FORECAST).fmt(" %s", tm);
    const bool ao = wxv(WX_AIR, a), so = wxv(WX_SST, b);
    tempCard(c, y + 2, h, T_AIR_TEMP, ao, a, ao ? fc : Line(T_NO_DATA), old);
    tempCard(c, y + 2 + h, h, T_SEA_TEMP, so, b, so ? fc : Line(T_NO_DATA), old);
    // three real probes: never filled from the forecast
    const float p[3] = { sen_.waterC, sen_.engineC, sen_.batteryC };
    const Tx nm[3] = { T_WATER_TEMP, T_ENGINE_TEMP, T_BATT_TEMP };
    for (int i = 0; i < 3; i++) tempCard(c, y + 2 + (2 + i) * h, h, nm[i], !isnan(p[i]), p[i], isnan(p[i]) ? Line(T_NO_SENSOR) : Line(T_SRC_SENSOR).add(", ").add(T_NOW_WORD), false);
    wxFooter(c, 276);
    return;
  }
  if (g == G_WIND || g == G_WAVE) {
    const bool wind = g == G_WIND;
    const float lim = wind ? set_.maxWindKnots : set_.maxWaveM;
    const bool ok = wxv(wind ? WX_WIND : WX_WAVE, a), old = wxOld();
    const int cy = y + 78;
    gauge(c, 92, cy, 64, ok ? a / (lim * 1.5f) : 0, !ok || old ? t.mute : levelColor(a, lim, wind ? t.gWind : t.gWave));
    // the limit mark sits at two thirds of the scale
    const float q = (-90 + 120) * 0.01745329f;
    c.line(92 + 46 * sinf(q), cy - 46 * cosf(q), 92 + 69 * sinf(q), cy - 69 * cosf(q), 3, t.ink);
    c.text(92, cy - 22, F34, ok && !old ? t.ink : t.mute, ok ? Line().fmt("%.*f", wind ? 0 : 1, wind ? uSpeed(a) : a) : Line("--"), AL_CENTER, 92);
    c.text(92, cy - 2, F15, t.mute, wind ? nSpeed() : "m", AL_CENTER);
    // direction it comes from
    const bool dk = wxv(wind ? WX_WDIR : WX_WAVEDIR, b);
    dial(c, 198, y + 54, 27, 0, b + 180, wind ? t.gWind : t.gWave, dk && !old);
    c.text(198, y + 94, F13, t.mute, dk ? Line(T_DIRECTION).add(" ").add(cardinal(b)) : Line(T_NA), AL_CENTER, 78);
    const int yl = cy + 16;
    const Tx lv = levelText(ok, a, lim);
    const bool bad = lv == T_ABOVE, mid = lv == T_NEAR || lv == T_NOT_CHECKED;
    c.round(8, yl + 12, 224, 24, 5, bad ? t.crit : mid ? t.warn : t.ok);
    c.text(120, yl + 24, F15, bad ? t.critInk : mid ? t.warnInk : t.okInk, lv == T_NOT_CHECKED ? Line(lv) : Line(lv).fmt(": %.*f %s", wind ? 0 : 1, wind ? uSpeed(lim) : lim, wind ? nSpeed() : "m"), AL_CENTER, 216);
    const int r1 = yl + 50, gap = 244 - r1 < 42 ? 244 - r1 : 42;
    if (wind) {
      two(r1, wxText(WX_GUST, 0, ""), T_GUSTS, trend(WX_WIND, 1.5f), T_TREND);
      two(r1 + gap, stat(WX_WIND, false, 0, ""), T_AVG24, stat(WX_WIND, true, 0, ""), T_MAX24);
    } else {
      two(r1, ok ? Line(seaStateText(a)) : Line(T_NA), T_SEA_STATE, wxText(WX_WPER, 0, " s"), T_PERIOD);
      two(r1 + gap, Line(T_NA), T_MAX_WAVE, stat(WX_WAVE, true, 1, " m"), T_MAX24);
    }
    wxFooter(c, 276);
    return;
  }
  if (g == G_SWELL) {
    const bool ok = wxv(WX_SWH, a), dk = wxv(WX_SWD, b);
    dial(c, 170, y + 80, 52, 0, b + 180, t.gSwell, dk && !wxOld());
    c.text(62, y + 66, F34, ok && !wxOld() ? t.ink : t.mute, ok ? Line().fmt("%.1f m", a) : Line("--"), AL_CENTER, 104);
    c.text(62, y + 92, F13, t.mute, T_HEIGHT, AL_CENTER);
    c.text(170, y + 150, F15, t.mute, dk ? Line(T_DIRECTION).add(" ").add(cardinal(b)).fmt(" %03.0f%s", b, kDeg) : Line(T_NA), AL_CENTER, 130);
    c.rect(12, y + 166, 216, 1, t.line);
    two(y + 182, wxText(WX_SWP, 0, " s"), T_PERIOD, stat(WX_SWH, true, 1, " m"), T_MAX24);
    wxFooter(c, 276);
    return;
  }
  if (g == G_CURRENT) {
    const bool ok = wxv(WX_CUR, a), dk = wxv(WX_CURD, b);
    dial(c, 66, y + 66, 46, 0, b, t.gCur, dk && !wxOld());
    c.text(176, y + 46, F34, ok && !wxOld() ? t.ink : t.mute, ok ? Line().fmt("%.1f", uSpeed(a)) : Line("--"), AL_CENTER);
    c.text(176, y + 70, F15, t.mute, nSpeed(), AL_CENTER);
    c.text(176, y + 92, F15, t.ink, dk ? Line(T_TOWARDS).add(" ").add(cardinal(b)) : Line(T_NA), AL_CENTER, 116);
    c.rect(12, y + 130, 216, 1, t.line);
    float l0;
    const bool lk = wxv(WX_LEVEL, l0);
    two(y + 146, lk ? Line().fmt("%+.2f m", l0) : Line(T_NA), T_SEA_LEVEL, trend(WX_LEVEL, 0.05f), T_TREND);
    // next turn of the modelled level, to the hour
    if (lk && epoch_) for (int i = 1; i < 14; i++) {
      float p, q, r;
      if (!gWx.at(WX_LEVEL, now + (i - 1) * 3600, p) || !gWx.at(WX_LEVEL, now + i * 3600, q) || !gWx.at(WX_LEVEL, now + (i + 1) * 3600, r)) break;
      if ((q > p && q >= r) || (q < p && q <= r)) {
        char b2[8];
        fClock(b2, sizeof b2, (now + 1800) / 3600 * 3600 + i * 3600);
        c.text(120, y + 188, F18, t.ink, Line(q > p ? T_HIGH_TIDE : T_LOW_TIDE).fmt(" ~%s  %+.1f m", b2, q), AL_CENTER, 226);
        break;
      }
    }
    c.text(120, y + 208, F13, t.mute, T_TIDE_NOTE, AL_CENTER, 226);
    wxFooter(c, 276);
    return;
  }
  // air and sky
  const bool ok = wxv(WX_CODE, a);
  c.text(12, y + 16, F24, ok && !wxOld() ? t.ink : t.mute, ok ? Line(wxCodeText((int)a)) : Line(T_NA), AL_LEFT, 216);
  const int rh = (266 - y - 32) / 9;
  uint32_t rise = 0, set = 0;
  char r1[8] = "--", r2[8] = "--";
  if (epoch_) { sunTimes(lat_, lon_, now, rise, set); fClock(r1, sizeof r1, rise); fClock(r2, sizeof r2, set); }
  const Line tr = trend(WX_PRES, 1);
  struct { Tx l; Line v; } row[9] = {
    { T_PRESSURE, wxv(WX_PRES, b) ? Line().fmt("%.0f %s", b, nPres()) : Line(T_NA) },
    { T_HUMIDITY, wxText(WX_HUM, 0, " %") },
    { T_VISIBILITY, wxv(WX_VIS, b) ? Line().fmt("%.0f %s", gUnits.nm ? b / 1.852f : b, nDist()) : Line(T_NA) },
    { T_RAIN, wxText(WX_RAIN, 1, " mm") },
    { T_CLOUD, wxText(WX_CLOUD, 0, " %") },
    { T_UV, wxText(WX_UV, 0, "") },
    { T_SUNRISE, Line(r1) },
    { T_SUNSET, Line(r2) },
    { T_S_CHL, chlText(cellAround(lat_, lon_), false) },  // in the square the boat is in
  };
  const uint32_t ca = gMarineStore.meta.chlAt;
  Line sat(T_S_SATELLITE);
  if (ca) { int yr, mo, d, h, mi; civil(ca, yr, mo, d, h, mi); sat.fmt(" %d %s", d, monthNames()[mo - 1]); }
  for (int i = 0; i < 9; i++) {
    const int yy = y + 32 + i * rh;
    c.rect(12, yy, 216, 1, t.line);
    c.text(12, yy + rh / 2, F15, t.mute, row[i].l, AL_LEFT, 100);
    if (i == 0) c.text(150, yy + rh / 2, F13, t.mute, tr, AL_RIGHT, 70);
    if (i == 8 && ca) c.text(158, yy + rh / 2, F13, t.mute, sat, AL_RIGHT, 82);
    if (i == 6 || i == 7) c.text(176, yy + rh / 2, F13, t.mute, T_SRC_CALC, AL_RIGHT, 66);
    c.text(228, yy + rh / 2, i == 8 ? F15 : F18, wxOld() && i < 6 ? t.mute : t.ink, row[i].v, AL_RIGHT, i == 0 ? 74 : i == 8 ? 68 : 100);
  }
  wxFooter(c, 276);
}

}  // namespace mui
