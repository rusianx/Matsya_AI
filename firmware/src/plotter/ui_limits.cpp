// Maritime boundaries and special zones: their lines on the chart, the warnings, and the pages about them.
#include "ui.h"
#include <math.h>
#include "../nav_engine.h"

namespace mui {

static const Tx kKind[LK_COUNT] = { T_B_K_INTL, T_B_K_EEZ, T_B_K_CZ24, T_B_K_TS12, T_B_K_CORE, T_B_K_SANCT, T_B_K_BUFFER, T_B_K_ESZ };
static const Tx kRule[LR_COUNT] = { T_B_R_NONE, T_B_R_PERMIT, T_B_R_TRAWL };
static const uint8_t kCodes[4] = { SGC_LIMIT_CROSSED, SGC_MPA_ZONE, SGC_LIMIT_NEAR, SGC_ZONE_NEAR };

static Line day(uint32_t e) {
  int y, mo, d, h, mi;
  civil(e, y, mo, d, h, mi);
  return Line().fmt("%d %s %d", d, monthNames()[mo - 1], y);
}

// ---------------------------------------------------------------- watching
void Plotter::watchLimits() {
  if (!watch_.update(gLimits, gps_, set_.maxHdopWarn, epoch_, ms_)) return;
  saveLimitLog();
  lastEval_ = 0;  // say it now, not at the next half second
  const LimitEvent& e = watch_.event();
  if (e.kind == LK_TS12) toast(e.what == LW_ENTER ? T_B_12_OUT : T_B_12_IN);
  if (e.kind == LK_CZ24) toast(e.what == LW_ENTER ? T_B_24_OUT : T_B_24_IN);
}
void Plotter::limitsChanged() {
  watch_.reset();  // the numbers mean other boundaries now
  for (int8_t& i : shownLimit_) i = -1;
  checkLimit_ = -1;
  if (view_ == V_BORDERS || view_ == V_BORDER) { cur_[V_BORDERS] = 0; open(V_CHART, true); }
  if (view_ == V_CHECK) open(V_CHART, true);
  lastEval_ = 0;
}
int Plotter::limitOf(uint8_t code) const {
  switch (code) {
    case SGC_LIMIT_CROSSED: return watch_.crossed(gLimits, false);
    case SGC_MPA_ZONE:      return watch_.crossed(gLimits, true);
    case SGC_LIMIT_NEAR:    return watch_.approaching(gLimits, false);
    case SGC_ZONE_NEAR:     return watch_.approaching(gLimits, true);
    default:                return watch_.nearest(gLimits);
  }
}
void Plotter::limitAlerts(SafetyExtra& x) {
  LimitAlert* const a[4] = { &x.crossed, &x.zone, &x.limitNear, &x.zoneNear };
  for (int k = 0; k < 4; k++) {
    const bool near = k >= 2;
    // OK was pressed: it counts for the boundary that was on the screen, not for one that came up since
    if (shownLimit_[k] >= 0 && gSafetyGate.acknowledged(kCodes[k])) watch_.see(shownLimit_[k], near);
    const int i = limitOf(kCodes[k]);
    shownLimit_[k] = (int8_t)i;
    a[k]->on = i >= 0;
    a[k]->seen = i >= 0 && (near ? watch_.at(i).nearSeen : watch_.at(i).seen);
    a[k]->severity = k == 0 && i >= 0 && gLimits.area(i).kind == LK_INTL ? SG_CRITICAL : SG_WARNING;
    a[k]->name = i >= 0 ? gLimits.area(i).name : "";
  }
  x.limitUnsure = watch_.unsure();
  x.limitNoData = !gLimits.has() || gLimits.old(epoch_) || (gps_.valid && watch_.uncovered());
}

// ---------------------------------------------------------------- on the chart
// Every kind has its own pattern as well as its colour, so they can be told apart in red night mode.
void Plotter::drawLimits(Canvas& c) {
  const Theme& t = th();
  // Lines are cut at the map, not at the strip: the pixels must not depend on how the screen is divided.
  const float L = chX_ - 8, R = chX_ + chW_ + 8, T = chY_ - 8, B = chY_ + chH_ + 8, sT = c.clipY0() - 4, sB = c.clipY1() + 4;
  for (int i = 0; i < gLimits.count(); i++) {
    const LimitArea& a = gLimits.area(i);
    const bool zone = isZone(a.kind);
    if (!(zone ? set_.showMpa : set_.showLimits)) continue;
    float x0, y0, x1, y1;
    project(a.la1 * 1e-6, a.lo0 * 1e-6, x0, y0);
    project(a.la0 * 1e-6, a.lo1 * 1e-6, x1, y1);
    if (x1 < L || x0 > R || y1 < sT || y0 > sB) continue;
    const LimitPt* p = gLimits.pts(i);
    if (zone && x1 - x0 < 5 && y1 - y0 < 5) {
      c.disc((x0 + x1) / 2, (y0 + y1) / 2, 3.5f, t.casing);
      c.disc((x0 + x1) / 2, (y0 + y1) / 2, 2.5f, t.fish);
      continue;
    }
    // straight from the stored numbers: one multiplication and one addition per point
    float ox, oy, qx, qy;
    const int32_t la0 = p[0].la, lo0 = p[0].lo;
    project(la0 * 1e-6, lo0 * 1e-6, ox, oy);
    project(la0 * 1e-6 + 1, lo0 * 1e-6 + 1, qx, qy);
    const float kx = (qx - ox) * 1e-6f, ky = (oy - qy) * 1e-6f;
    auto px = [&](int k) { return ox + (p[k].lo - lo0) * kx; };
    auto py = [&](int k) { return oy - (p[k].la - la0) * ky; };
    const bool strict = a.kind == LK_CORE || a.kind == LK_SANCT;
    if (zone) {
      c.parityBegin();
      for (int k = 0, j = a.n - 1; k < a.n; j = k++) c.parityEdge(px(j), py(j), px(k), py(k));
      c.parityHatch(t.fish, strict ? 6 : 11, strict);
    }
    float w, on, off;
    Color col;
    switch (a.kind) {
      case LK_INTL: w = 3.2f; on = 14; off = 5; col = t.danger; break;
      case LK_EEZ:  w = 2.4f; on = 12; off = 6; col = t.fish; break;
      case LK_CZ24: w = 1.6f; on = 2;  off = 6; col = t.gWave; break;
      case LK_TS12: w = 1.8f; on = 8;  off = 5; col = t.gWave; break;
      case LK_CORE: case LK_SANCT: w = 2.2f; on = off = 0; col = t.fish; break;
      default:      w = 1.8f; on = 6;  off = 4; col = t.fish; break;
    }
    const int segs = a.ring ? a.n : a.real - 1;
    float ax = px(0), ay = py(0), gone = 0;  // gone: length so far, so the dashes run on across the corners
    for (int k = 1; k <= segs; k++) {
      const float bx = px(k == a.n ? 0 : k), by = py(k == a.n ? 0 : k), dx = bx - ax, dy = by - ay, len = sqrtf(dx * dx + dy * dy);
      // only the part on the map
      float u = 0, v = 1;
      auto cut = [&](float q, float r) {
        if (q == 0) return r >= 0;
        const float s = r / q;
        if (q < 0) { if (s > u) u = s; } else if (s < v) v = s;
        return u <= v;
      };
      if (len > 0 && fmaxf(ay, by) > sT && fminf(ay, by) < sB && cut(-dx, ax - L) && cut(dx, R - ax) && cut(-dy, ay - T) && cut(dy, B - ay)) {
        if (a.kind == LK_INTL) c.line(ax + dx * u, ay + dy * u, ax + dx * v, ay + dy * v, 5.4f, t.casing);
        if (on <= 0) c.line(ax + dx * u, ay + dy * u, ax + dx * v, ay + dy * v, w, col);
        else {
          const float per = on + off, end = v * len;
          for (float s = floorf((gone + u * len) / per) * per - gone; s < end; s += per) {
            const float s0 = fmaxf(s, u * len), s1 = fminf(s + on, end);
            if (s1 > s0) c.line(ax + dx * s0 / len, ay + dy * s0 / len, ax + dx * s1 / len, ay + dy * s1 / len, w, col);
          }
        }
      }
      gone = fmodf(gone + len, (on + off) > 0 ? on + off : 1);
      ax = bx; ay = by;
    }
  }
}
// A name where the line is closest to the middle of the map; a zone is named in its middle.
void Plotter::limitLabels() {
  const float L = chX_ + 12, R = chX_ + chW_ - 12, T = chY_ + 14, B = chY_ + chH_ - 26, mx = chX_ + chW_ * 0.4f, my = chY_ + chH_ * 0.4f;
  for (int i = 0; i < gLimits.count(); i++) {
    const LimitArea& a = gLimits.area(i);
    if (!(isZone(a.kind) ? set_.showMpa : set_.showLimits)) continue;
    float x0, y0, x1, y1;
    project(a.la1 * 1e-6, a.lo0 * 1e-6, x0, y0);
    project(a.la0 * 1e-6, a.lo1 * 1e-6, x1, y1);
    if (x1 < L || x0 > R || y1 < T || y0 > B) continue;
    if (isZone(a.kind)) {
      if (y1 - y0 > 12) addLabel((int)((x0 + x1) / 2), (int)(a.kind == LK_BUFFER || a.kind == LK_ESZ ? y1 - 6 : (y0 + y1) / 2), F13, L_LIMIT, i);
      continue;
    }
    const LimitPt* p = gLimits.pts(i);
    float best = 1e9f, lx = 0, ly = 0, ax, ay, bx, by;
    project(p[0].la * 1e-6, p[0].lo * 1e-6, ax, ay);
    for (int k = 1; k < a.real; k++, ax = bx, ay = by) {
      project(p[k].la * 1e-6, p[k].lo * 1e-6, bx, by);
      const float dx = bx - ax, dy = by - ay, q = dx * dx + dy * dy;
      float s = q > 0 ? ((mx - ax) * dx + (my - ay) * dy) / q : 0;
      s = s < 0 ? 0 : s > 1 ? 1 : s;
      const float x = ax + s * dx, y = ay + s * dy, d = (x - mx) * (x - mx) + (y - my) * (y - my);
      if (x > L && x < R && y > T && y < B && d < best) { best = d; lx = x; ly = y; }
    }
    if (best < 1e9f) addLabel((int)lx + 7, (int)ly, F13, L_LIMIT, i);
  }
}

// ---------------------------------------------------------------- the warning
Tx Plotter::limitTitle(uint8_t code, bool brief) const {
  const int i = limitOf(code);
  const uint8_t k = i >= 0 ? gLimits.area(i).kind : (uint8_t)LK_INTL;
  switch (code) {
    case SGC_LIMIT_CROSSED: return brief ? T_B_CROSSED_S : k == LK_EEZ ? T_B_CROSSED_EEZ : T_B_CROSSED;
    case SGC_MPA_ZONE:      return brief ? T_B_IN_S : k == LK_ESZ ? T_B_IN_ZONE : T_B_IN_MPA;
    case SGC_LIMIT_NEAR:    return brief ? T_B_NEAR_S : T_B_NEAR;
    case SGC_ZONE_NEAR:     return brief ? T_B_NEAR_ZONE_S : T_B_NEAR_ZONE;
    default:                return brief ? T_B_UNSURE_S : T_B_UNSURE;
  }
}
// The words on top, the boat and the border on the map below.
void Plotter::drawLimitAlert(Canvas& c) {
  const Theme& t = th();
  const int i = limitOf(alertCode_);
  const bool crit = alertCode_ == SGC_LIMIT_CROSSED && i >= 0 && gLimits.area(i).kind == LK_INTL;
  const Color bg = crit ? t.crit : t.warn, f = crit ? t.critInk : t.warnInk;
  drawMap(c);
  c.rect(0, 20, SCR_W, LIMIT_Y - 20, bg);
  c.rect(0, LIMIT_Y - 2, SCR_W, 2, f);
  c.wrap(8, 37, 224, F24, f, limitTitle(alertCode_, false), AL_CENTER, 25, 2);
  if (i < 0) return;
  const LimitArea& a = gLimits.area(i);
  const bool in = alertCode_ == SGC_LIMIT_CROSSED || alertCode_ == SGC_MPA_ZONE;
  Line n(a.name);
  if (!in && gps_.valid && watch_.at(i).dist >= 0) { char b[16]; fDist(b, sizeof b, watch_.at(i).dist); n.fmt("  %s", b); }
  c.text(120, 88, F18, f, n, AL_CENTER, 230);
  c.text(120, 107, F15, f, kKind[a.kind], AL_CENTER, 230);
  c.rect(12, 118, 216, 1, f);
  c.text(120, 129, F15, f, in && watch_.at(i).left ? T_B_OUT_NOW : isZone(a.kind) ? kRule[a.rule] : T_B_D_LINE, AL_CENTER, 230);
  c.text(120, 147, F13, f, a.src, AL_CENTER, 232);
  c.text(120, 163, F13, f, a.official ? Line(T_B_DATED).add(": ").add(day(a.date)) : Line(T_B_CALC), AL_CENTER, 232);
}

// ---------------------------------------------------------------- pages
Line Plotter::limitState(int i) const {
  const LimitWatch::State& s = watch_.at(i);
  const bool zone = isZone(gLimits.area(i).kind);
  if (!gps_.valid || s.side < 0 || s.dist < 0) return Line(T_B_UNKNOWN);
  if (s.side) return Line(zone ? T_B_INSIDE : T_B_BEYOND);
  return Line(s.near ? T_B_CLOSE : zone ? T_B_OUTSIDE : T_B_THIS_SIDE);
}
void Plotter::rowBorder(int i, Row& r) {
  r.more = true;
  if (i == gLimits.count()) { r.a.add(T_B_LOG); r.b.fmt("%d", (int)watch_.log().n); return; }
  r.a.add(gLimits.area(i).name);
  r.sub = limitState(i);
  if (gps_.valid && watch_.at(i).dist >= 0) { char b[16]; fDist(b, sizeof b, watch_.at(i).dist); r.sub.add(", ").add(b); }
}
void Plotter::drawBorders(Canvas& c) {
  const Theme& t = th();
  const int y = top();
  const bool none = !gLimits.has() || (gps_.valid && watch_.uncovered()), bad = none || gLimits.old(epoch_);
  Line l;
  if (none) l.add(T_B_NO_DATA);
  else l.add(bad ? T_B_OLD : T_B_READ).add(": ").add(day(gLimits.retrieved())).add(", ").add(gLimits.builtIn() ? T_S_BUILTIN : T_LAST_SYNC);
  c.rect(0, y, SCR_W, 32, bad ? t.warn : t.card);
  c.text(120, y + 9, F13, bad ? t.warnInk : t.ink, l, AL_CENTER, 232);
  c.text(120, y + 24, F13, bad ? t.warnInk : t.mute, T_B_ZONES_MH, AL_CENTER, 232);
  list(c, y + 33, gLimits.count() + 1, cur_[V_BORDERS], 38, &Plotter::rowBorder);
}
void Plotter::drawBorder(Canvas& c) {
  const Theme& t = th();
  const int i = cur_[V_BORDERS];
  if (i >= gLimits.count()) return;
  const LimitArea& a = gLimits.area(i);
  int y = top() + 16;
  c.text(12, y, F24, t.ink, a.name, AL_LEFT, 216);
  c.text(12, y + 22, F15, t.mute, kKind[a.kind], AL_LEFT, 216);
  y += 46;
  auto row = [&](Tx k, const Line& v, bool warn) {
    if (warn) c.rect(0, y - 10, SCR_W, 20, t.warn);
    c.text(12, y, F13, warn ? t.warnInk : t.mute, k, AL_LEFT, 60);
    c.text(228, y, F15, warn ? t.warnInk : t.ink, v, AL_RIGHT, 154);
    y += 23;
  };
  Line d("--");
  if (gps_.valid && watch_.at(i).dist >= 0) { char b[16]; fDist(b, sizeof b, watch_.at(i).dist); d = Line(b); }
  row(T_B_STATE, limitState(i), watch_.at(i).side == 1 && a.kind != LK_CZ24 && a.kind != LK_TS12);
  row(T_DIST, d, false);
  row(T_B_RULE, Line(kRule[a.rule]), false);
  row(T_B_BASIS, Line(a.official ? T_B_OFFICIAL : T_B_CALC), false);
  row(T_B_DATED, day(a.date), false);
  c.text(12, y, F13, t.mute, Line(T_S_SOURCE).add(":"), AL_LEFT, 216);
  c.text(12, y + 16, F15, t.ink, a.src, AL_LEFT, 216);
  c.text(120, 276, F13, t.mute, T_B_NOT_LEGAL, AL_CENTER, 216);
}
void Plotter::rowLog(int i, Row& r) {
  const LimitEvent& e = watch_.log().e[i];
  const bool zone = isZone(e.kind), in = e.what == LW_ENTER;
  r.a.add(zone ? (in ? T_B_ENTERED : T_B_LEFT) : in ? T_B_OVER : T_B_BACK_OVER).add(": ").add(e.name);
  if (e.epoch) { char b[8]; fClock(b, sizeof b, e.epoch); r.sub = day(e.epoch); r.sub.add(", ").add(b); }
  else r.sub.add("--");
}

}  // namespace mui
