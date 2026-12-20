// The nautical chart: water by depth, land, marks, spot depths, route, track and boat.
#include "ui.h"
#include <math.h>
#include "../nav_engine.h"

namespace mui {

constexpr float M_LA = 110.57f * CH_LATS / 65535.0f;  // km per latitude unit
constexpr float M_LO = 105.6f * CH_LONS / 65535.0f;   // km per longitude unit at 18.5 N

static inline float ula(double lat) { return (float)((lat - CH_LAT0) / CH_LATS * 65535.0); }
static inline float ulo(double lon) { return (float)((lon - CH_LON0) / CH_LONS * 65535.0); }

struct Town { float lat, lon; Tx name; bool big; };
static const Town kTowns[] = { { 19.06f, 72.90f, T_T_MUMBAI, true }, { 16.99f, 73.36f, T_T_RATNAGIRI, true }, { 19.97f, 72.75f, T_T_DAHANU, true },
                               { 18.87f, 72.96f, T_T_URAN, false }, { 18.74f, 73.09f, T_T_PEN, false }, { 17.76f, 73.19f, T_T_DAPOLI, false } };
constexpr int TOWNS = sizeof kTowns / sizeof kTowns[0];

void Plotter::chartSetup(int x, int y, int w, int h, double lat, double lon, float ppk) {
  chX_ = x; chY_ = y; chW_ = w; chH_ = h; ppk_ = ppk;
  kx_ = M_LO * ppk; ky_ = M_LA * ppk;
  mx_ = x + w / 2.0f - ulo(lon) * kx_;
  my_ = y + h / 2.0f + ula(lat) * ky_;
}
void Plotter::project(double lat, double lon, float& x, float& y) const {
  x = mx_ + ulo(lon) * kx_;
  y = my_ - ula(lat) * ky_;
}

Line Plotter::labelText(uint8_t k, int ref) const {
  if (k == L_HBR) return Line(kHarbourName[ref]);
  if (k == L_TOWN) return Line(kTowns[ref].name);
  if (k == L_MARK) return Line().fmt("%d", ref + 1);
  if (k == L_LIMIT) return Line(gLimits.area(ref).name);
  if (k == L_SPOT) {
    SpotView s;
    Line l;
    if (!spotAt(ref, s)) return l;
    char b[16];
    if (set_.spotNames) { if (!s.cell) l.add(s.name); else { spotId(s.lat, s.lon, b, sizeof b); l.add(b); } }
    if (set_.spotScores && s.cell) l.fmt(set_.spotNames ? " %.0f%%" : "%.0f%%", s.prob / 10.0f);
    return l;
  }
  const float d = uDepth(kSoundings[ref].m);
  return Line().fmt(gUnits.depth == DU_FATHOM && d < 10 ? "%.1f" : "%.0f", d);
}
// First come, first served: a label that would touch an earlier one is dropped.
void Plotter::addLabel(int x, int y, uint8_t font, uint8_t kind, int ref, int off) {
  if (lblN_ >= LABELS) return;
  const int w = labelText(kind, ref).width((FontId)font), h = kind == L_SOUND ? 13 : 15, gap = kind == L_SOUND ? 12 : 3;
  if (kind != L_SOUND && x + w > chX_ + chW_ - 4) x -= w + 2 * off;  // flip to the left side of the symbol
  if (kind == L_SOUND) x -= w / 2;
  if (x < chX_ + 2 || x + w > chX_ + chW_ - 2 || y < chY_ + 8 || y > chY_ + chH_ - 8) return;
  const bool ctl = view_ == V_CHART;
  if (ctl && x + w > 206 && y > chY_ + 24 && y < chY_ + 126) return;  // zoom controls
  if (ctl && x < 46 && y < chY_ + 46) return;                          // compass
  if (view_ != V_CHECK && x < 84 && y > chY_ + chH_ - 24) return;                   // scale bar
  for (int i = 0; i < nMark_; i++) {  // no text on a marker
    const int r = mark_[i].sel || mark_[i].rec ? 21 : 15;
    if (x < mark_[i].x + r && x + w > mark_[i].x - r && abs(y - mark_[i].y) < r + 4) return;
  }
  for (int i = 0; i < lblN_; i++)
    if (x < lbl_[i].x + lbl_[i].w + gap && lbl_[i].x < x + w + gap && abs(y - lbl_[i].y) < h) return;
  const Lbl l = { (int16_t)x, (int16_t)y, (int16_t)w, font, kind, (int16_t)ref };
  lbl_[lblN_++] = l;
}
void Plotter::chartLabels() {
  lblN_ = 0;
  float x, y;
  const float x1 = chX_ + chW_, y1 = chY_ + chH_;
  if (set_.showLanding) for (int i = 0; i < LANDING_CENTRE_COUNT; i++) {
    project(kLandingCentres[i].lat, kLandingCentres[i].lon, x, y);
    if (x > chX_ && x < x1 && y > chY_ && y < y1) addLabel((int)x + 9, (int)y, F15, L_HBR, i);
  }
  limitLabels();
  if (ppk_ > 1.2f && (set_.spotNames || set_.spotScores)) for (int i = 0; i < nMark_; i++) {
    SpotView s;
    if (mark_[i].n > 1 || !spotAt(mark_[i].i, s) || (s.zone && !set_.spotNames)) continue;
    if (mark_[i].x > chX_ && mark_[i].x < x1 && mark_[i].y > chY_ && mark_[i].y < y1) {
      const int off = mark_[i].sel || mark_[i].rec ? 22 : 16;
      addLabel(mark_[i].x + off, mark_[i].y, F15, L_SPOT, mark_[i].i, off);
    }
  }
  if (ppk_ < 30) for (int i = 0; i < TOWNS; i++) {
    if (!kTowns[i].big && ppk_ < 2) continue;
    project(kTowns[i].lat, kTowns[i].lon, x, y);
    if (x > chX_ && x < x1 && y > chY_ && y < y1) addLabel((int)x, (int)y, F13, L_TOWN, i);
  }
  if (!set_.showSoundings) return;
  // show a level only when its points are far enough apart on screen (4.4 km grid at level 3)
  const int lv = 4.4f * ppk_ > 38 ? 3 : 8.9f * ppk_ > 38 ? 2 : 17.7f * ppk_ > 38 ? 1 : 0;
  if (lv == 0 && 35 * ppk_ < 30) return;
  const float la0 = (my_ - y1) / ky_, la1 = (my_ - chY_) / ky_, lo0 = (chX_ - mx_) / kx_, lo1 = (x1 - mx_) / kx_;
  for (int i = 0; i < kSoundingCount; i++) {
    const Sounding& s = kSoundings[i];
    if (s.level > lv || s.la < la0 || s.la > la1 || s.lo < lo0 || s.lo > lo1) continue;
    addLabel((int)(mx_ + s.lo * kx_), (int)(my_ - s.la * ky_), F13, L_SOUND, i);
  }
}

// Walk one shape in screen pixels, skipping whatever cannot touch this strip.
struct Walker {
  Canvas& c;
  float mx, my, kx, ky;
  void fill(const ChartShape& s) const {
    const int top = c.clipY0(), bot = c.clipY1(), L = c.clipX0(), R = c.clipX1();
    if (s.shelf) {  // same west-edge rule as chart_query.cpp
      const uint16_t* f = kChartPts + 2 * kChartChunks[s.chunk].first;
      if (f[0] < 65535) c.parityEdge(mx + f[1] * kx, my - f[0] * ky, mx + f[1] * kx, my - 65535 * ky);
    }
    for (int k = s.chunk; k < s.chunk + s.count; k++) {
      const ChartChunk& q = kChartChunks[k];
      if (my - q.la0 * ky < top || my - q.la1 * ky > bot || mx + q.lo0 * kx > R) continue;
      const uint16_t* p = kChartPts + 2 * q.first;
      float x0 = mx + p[1] * kx, y0 = my - p[0] * ky;
      if (mx + q.lo1 * kx < L) {  // wholly to the left: only the ends matter for parity
        p += 2 * (q.n - 1);
        c.parityEdge(x0, y0, mx + p[1] * kx, my - p[0] * ky);
        continue;
      }
      for (int i = 1; i < q.n; i++) {
        p += 2;
        const float x = mx + p[1] * kx, y = my - p[0] * ky;
        c.parityEdge(x0, y0, x, y);
        x0 = x; y0 = y;
      }
    }
  }
  void stroke(const ChartShape& s, float w, Color col) const {
    const float top = c.clipY0() - w, bot = c.clipY1() + w, L = c.clipX0() - w, R = c.clipX1() + w;
    for (int k = s.chunk; k < s.chunk + s.count; k++) {
      const ChartChunk& q = kChartChunks[k];
      if (my - q.la0 * ky < top || my - q.la1 * ky > bot || mx + q.lo0 * kx > R || mx + q.lo1 * kx < L) continue;
      const uint16_t* p = kChartPts + 2 * q.first;
      float x0 = mx + p[1] * kx, y0 = my - p[0] * ky;
      for (int i = 1; i < q.n; i++) {
        p += 2;
        const float x = mx + p[1] * kx, y = my - p[0] * ky;
        // merge sub-pixel steps when zoomed out
        if (i < q.n - 1 && fabsf(x - x0) + fabsf(y - y0) < 1.5f) continue;
        if (!((y0 < top && y < top) || (y0 > bot && y > bot) || (x0 < L && x < L) || (x0 > R && x > R))) c.line(x0, y0, x, y, w, col);
        x0 = x; y0 = y;
      }
    }
  }
};

void Plotter::chartBase(Canvas& c) {
  const Theme& t = th();
  const Walker w = { c, mx_, my_, kx_, ky_ };
  c.rect(chX_, chY_, chW_, chH_, t.deep);
  if (set_.showBathy) {
    for (int i = kLandShapes; i < kChartShapeCount; i++) {
      const ChartShape& s = kChartShapes[i];
      if (!s.shelf || s.depth > 100) continue;
      c.parityBegin();
      w.fill(s);
      c.parityFill(s.depth == 100 ? t.d100 : s.depth == 50 ? t.d50 : s.depth == 20 ? t.d20 : t.d10);
    }
    for (int i = kLandShapes; i < kChartShapeCount; i++) w.stroke(kChartShapes[i], 1, t.contour);
  }
  if (view_ != V_EXP && view_ != V_ALERT) drawSpotCells(c);  // under the land: a prediction is for the sea only
  c.parityBegin();
  for (int i = 0; i < kLandShapes; i++) w.fill(kChartShapes[i]);
  c.parityFill(t.land);
  for (int i = 0; i < kLandShapes; i++) w.stroke(kChartShapes[i], ppk_ < 1 ? 1 : 1.5f, t.coast);

  // beyond the charted area: say so instead of drawing empty sea
  float x0, y0, x1, y1;
  project(CH_LAT1, CH_WEST, x0, y0);
  project(CH_LAT0, CH_LON1, x1, y1);
  if (y0 > chY_) c.rect(chX_, chY_, chW_, (int)y0 - chY_, t.nochart);
  if (y1 < chY_ + chH_) c.rect(chX_, (int)y1, chW_, chY_ + chH_ - (int)y1, t.nochart);
  if (x0 > chX_) c.rect(chX_, chY_, (int)x0 - chX_, chH_, t.nochart);
  if (x1 < chX_ + chW_) c.rect((int)x1, chY_, chX_ + chW_ - (int)x1, chH_, t.nochart);
}

void Plotter::drawBoat(Canvas& c, float x, float y, bool live) {
  static const int8_t k[] = { 0, -14, 9, 10, 0, 5, -9, 10 };
  const Theme& t = th();
  float h;
  bool g;
  if (!headingOk(h, g)) {  // no idea which way it points: draw a plain dot
    c.disc(x, y, 8, t.casing); c.disc(x, y, 6, live ? t.ink : t.mute);
    return;
  }
  if (live) c.shape(x, y, h, k, 4, 1, t.ink, t.casing, 2);
  else c.shape(x, y, h, k, 4, 1, t.casing, t.mute, 2);
}
void Plotter::drawPin(Canvas& c, const Place& p, int num, bool now) {
  static const int8_t k[] = { 0, 0, -8, -11, -8, -18, -5, -22, 5, -22, 8, -18, 8, -11 };
  float x, y;
  project(p.lat, p.lon, x, y);
  if (x < chX_ - 12 || x > chX_ + chW_ + 12 || y < chY_ - 4 || y > chY_ + chH_ + 26) return;
  const Theme& t = th();
  c.shape(x, y, 0, k, 7, 1, now ? t.route : t.casing, now ? t.casing : t.route, 1.6f);
  c.text((int)x, (int)y - 14, F15, now ? t.casing : t.route, isHome(p) ? Line("H") : Line().fmt("%d", num), AL_CENTER);
}

void Plotter::chartOverlay(Canvas& c, const Place* pick) {
  const Theme& t = th();
  const int x1 = chX_ + chW_, y1 = chY_ + chH_;
  float x, y, u, v;
  auto in = [&](float a, float b, float m) { return a > chX_ - m && a < x1 + m && b > chY_ - m && b < y1 + m; };

  if (set_.showGrid) {
    const float st = ppk_ > 60 ? 0.02f : ppk_ > 20 ? 0.05f : ppk_ > 8 ? 0.1f : ppk_ > 2.5f ? 0.25f : 1;
    for (float a = ceilf((my_ - y1) / ky_ * CH_LATS / 65535 / st) * st; a < CH_LATS; a += st) { project(CH_LAT0 + a, CH_LON0, x, y); if (y < chY_) break; if (a > 0) c.rect(chX_, (int)y, chW_, 1, t.contour); }
    for (float a = 0; a < CH_LONS; a += st) { project(CH_LAT0, CH_LON0 + a, x, y); if (x > chX_ && x < x1) c.rect((int)x, chY_, 1, chH_, t.contour); }
  }
  drawLimits(c);
  if (set_.showHazards && ppk_ > 2.5f) for (int i = 0; i < kChartMarkCount; i++) {
    const ChartMark& m = kChartMarks[i];
    x = mx_ + m.lo * kx_; y = my_ - m.la * ky_;
    if (!in(x, y, 8) || (m.kind != 2 && ppk_ < 5)) continue;
    if (m.kind == 0) {  // rock or wreck: cross in a dotted circle
      c.line(x - 4, y, x + 4, y, 2, t.danger); c.line(x, y - 4, x, y + 4, 2, t.danger);
      if (ppk_ > 20) for (int a = 0; a < 360; a += 60) { const float q = a * 0.01745f; c.disc(x + 7.5f * sinf(q), y + 7.5f * cosf(q), 1, t.danger); }
    } else if (m.kind == 1) { c.ring(x, y, 2.5f, 4.5f, t.ink); c.line(x, y - 4, x, y - 9, 1.6f, t.ink); }
    else {  // light: star with a magenta flare
      static const int8_t fl[] = { 2, -2, 10, -14, 14, -10 };
      static const int8_t st[] = { 0, -6, 2, -2, 6, 0, 2, 2, 0, 6, -2, 2, -6, 0, -2, -2 };
      c.shape(x, y, 0, fl, 3, 1, t.route);
      c.shape(x, y, 0, st, 8, 0.9f, t.ink);
    }
  }
  if (set_.showLanding) for (int i = 0; i < LANDING_CENTRE_COUNT; i++) {
    project(kLandingCentres[i].lat, kLandingCentres[i].lon, x, y);
    if (!in(x, y, 8)) continue;
    c.round((int)x - 6, (int)y - 6, 12, 12, 3, t.ink);
    c.round((int)x - 4, (int)y - 4, 8, 8, 2, set_.homeKind == 1 && i == set_.homeIdx ? t.route : t.casing);
  }
  if (set_.homeKind == 2) {
    static const int8_t k[] = { 0, -9, 9, -1, 6, -1, 6, 8, -6, 8, -6, -1, -9, -1 };
    project(set_.homeLat, set_.homeLon, x, y);
    if (in(x, y, 12)) c.shape(x, y, 0, k, 7, 1, t.route, t.casing, 1.5f);
  }
  if (set_.showTrack) {
    bool was = false;
    const size_t n = gMarineFeatures.trackCount();
    for (size_t i = 0; i < n; i++) {
      const TrackPoint* p = gMarineFeatures.trackAt(i);
      project(p->lat, p->lon, x, y);
      if (was && (in(x, y, 0) || in(u, v, 0)) && fabsf(x - u) + fabsf(y - v) < 2000) c.line(u, v, x, y, 2, t.mute);
      u = x; v = y; was = true;
    }
    if (was && gps_.valid) { project(bLat_, bLon_, x, y); c.line(u, v, x, y, 2, t.mute); }
  }
  const AnchorWatchState& an = gMarineFeatures.anchor();
  if (an.active) {
    project(an.anchorLat, an.anchorLon, x, y);
    const float r = fmaxf(6, an.radiusM / 1000 * ppk_);
    if (in(x, y, r) && r < 400) { c.ring(x, y, r - 1, r + 1, an.dragging ? t.danger : t.ink); c.disc(x, y, 3, t.ink); }
  }
  drawSpotMarks(c);
  if (spotMode_ && sel_ && gps_.valid && !goingToSpot()) {  // which way it is from the boat; thin and black, unlike a route
    project(bLat_, bLon_, x, y); project(selLat_, selLon_, u, v);
    c.dash(x, y, u, v, 1.6f, 5, 5, t.ink);
  }
  // route: white casing under magenta, from the boat through every remaining point
  auto leg = [&](float ax, float ay, float bx, float by, bool dashed) {
    if (fabsf(ax - bx) + fabsf(ay - by) < 1) return;
    const float L = sqrtf((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
    c.line(ax, ay, bx, by, 6.5f, t.casing);
    if (dashed && L < 1500) c.dash(ax, ay, bx, by, 4, 9, 6, t.route); else c.line(ax, ay, bx, by, 4, t.route);
    if (L > 60 && L < 3000) {  // direction arrows
      static const int8_t k[] = { 0, -7, 6, 5, -6, 5 };
      const float dir = atan2f(bx - ax, ay - by) * 57.29578f;
      for (float s = 45; s < L - 20; s += 70) { const float px = ax + (bx - ax) * s / L, py = ay + (by - ay) * s / L; if (in(px, py, 8)) c.shape(px, py, dir, k, 3, 1, t.casing, t.route, 1.5f); }
    }
  };
  float bx, by;
  project(bLat_, bLon_, bx, by);
  const MobState& mob = gMarineFeatures.mob();
  float hd;
  bool g;
  if (havePos_ && in(bx, by, 20) && gps_.valid && !pick && headingOk(hd, g)) {  // heading line, under the route so it never hides it
    const float q = hd * 0.01745329f;
    c.line(bx + 14 * sinf(q), by - 14 * cosf(q), bx + 70 * sinf(q), by - 70 * cosf(q), 1.6f, t.ink);
  }
  if (pick) {
    project(pick->lat, pick->lon, u, v);
    if (checkLive_) leg(bx, by, u, v, checkLand_ >= 0);
    drawPin(c, *pick, 1, true);
  } else if (ex_.there()) {
    drawPin(c, ex_.dest, 1, true);
  } else if (route_.active()) {
    const float ar = MATSYA_ARRIVE_M / 1000.0f * ppk_;
    project(route_.target().lat, route_.target().lon, u, v);
    if (!route_.hasNext() && ar > 6 && ar < 400) c.ring(u, v, ar - 1, ar + 1, t.route);  // inside it counts as arrived
    if (havePos_ && !mob.active) { project(route_.target().lat, route_.target().lon, u, v); leg(bx, by, u, v, !gps_.valid); }
    for (int i = route_.leg(); i + 1 < route_.count(); i++) {
      project(route_.at(i).lat, route_.at(i).lon, x, y);
      project(route_.at(i + 1).lat, route_.at(i + 1).lon, u, v);
      leg(x, y, u, v, false);
    }
    for (int i = route_.count() - 1; i >= route_.leg(); i--) drawPin(c, route_.at(i), i + 1, i == route_.leg());
  }
  if (set_.showWaypoints) for (int i = 0; i < (int)MAX_WAYPOINTS; i++) {
    const WaypointSlot* w = gMarineFeatures.waypointAt((uint8_t)i);
    if (!w) continue;
    project(w->lat, w->lon, x, y);
    if (!in(x, y, 12)) continue;
    static const int8_t f[] = { 1, -16, 12, -12, 1, -8 };
    c.line(x, y, x, y - 16, 2, t.ink);
    c.shape(x, y, 0, f, 3, 1, t.route, t.casing, 0.8f);
    c.text((int)x + 4, (int)y, F13, t.ink, Line().fmt("%d", i + 1));
  }
  for (int i = 0; i < lblN_; i++) {
    const Lbl& l = lbl_[i];
    if (!c.sees(l.y - 12, 26)) continue;
    const Line s = labelText(l.kind, l.ref);
    if (l.kind == L_HBR || l.kind == L_SPOT || l.kind == L_LIMIT) c.blend(l.x - 2, l.y - 8, l.w + 4, 16, t.casing, 20);
    c.text(l.x, l.y, (FontId)l.font, l.kind == L_SOUND ? t.sound : l.kind == L_TOWN ? t.coast : t.ink, s);
  }
  if (mob.active && mob.posKnown) {
    project(mob.lat, mob.lon, u, v);
    if (gps_.valid) { c.line(bx, by, u, v, 6, t.casing); c.line(bx, by, u, v, 3.5f, t.danger); }
    c.disc(u, v, 12, t.casing); c.ring(u, v, 6, 10, t.danger); c.disc(u, v, 3, t.danger);
  }
  if (havePos_ && in(bx, by, 20)) {
    drawBoat(c, bx, by, gps_.valid);
  }
  drawRecPointer(c);
}

static void niceScale(float ppk, int& px, Line& l) {
  static const float k[] = { 1, 2, 5 };
  const float perUnit = gUnits.nm ? ppk * 1.852f : ppk;
  for (float d = 1000; d > 0.0005f; d /= 10) for (int i = 2; i >= 0; i--) {
    const float v = k[i] * d, p = v * perUnit;
    if (p > 66) continue;
    px = (int)p;
    if (!gUnits.nm && v < 0.999f) l.fmt("%.0f m", v * 1000); else l.fmt(v < 0.1f ? "%.2f %s" : v < 1 ? "%.1f %s" : "%.0f %s", v, nDist());
    return;
  }
}

// The chart with everything on it, and its scale. Leaves the canvas clipped to the map, except on the trip and alert pages.
void Plotter::drawMap(Canvas& c) {
  const Theme& t = th();
  c.clip(chX_, chY_, chW_, chH_);
  chartBase(c);
  chartOverlay(c, nullptr);

  // scale bar
  int px = 50;
  Line sl;
  niceScale(ppk_, px, sl);
  const int sy = chY_ + chH_ - 22;
  c.blend(4, sy, px + 12, 19, t.casing, 24);
  c.text(10, sy + 7, F13, t.ink, sl);
  c.rect(10, sy + 15, px, 2, t.ink); c.rect(10, sy + 12, 2, 5, t.ink); c.rect(8 + px, sy + 12, 2, 5, t.ink);
  if (view_ == V_EXP || view_ == V_ALERT) c.noClip();
}

void Plotter::drawChart(Canvas& c) {
  const Theme& t = th();
  drawMap(c);

  // small compass: north is always up on this chart, the needle is the boat's heading
  spotAgeChip(c);
  if (view_ != V_CHART) {  // the panel needs the room more than the compass and zoom controls
    if (view_ == V_PAN) {
      const int x = chX_ + chW_ / 2, y = chY_ + chH_ / 2;
      c.line(x - 24, y, x + 24, y, 4, t.casing); c.line(x, y - 24, x, y + 24, 4, t.casing);
      c.line(x - 23, y, x + 23, y, 2, t.danger); c.line(x, y - 23, x, y + 23, 2, t.danger);
    }
    c.noClip();
    if (view_ == V_SPOT) drawSpotDetail(c); else drawExplorePanel(c);
    return;
  }
  const int qx = 23, qy = chY_ + 22;
  static const int8_t nd[] = { 0, -13, 5, 9, 0, 5, -5, 9 };
  float h;
  bool fromGps;
  const bool hok = headingOk(h, fromGps);
  c.disc(qx, qy, 19, t.casing);
  c.ring(qx, qy, 17, 19, t.ink);
  c.text(qx, qy - 22 + 11, F13, t.ink, T_N, AL_CENTER);
  if (hok) c.shape(qx, qy + 2, h, nd, 4, 0.8f, t.route);

  // controls, next to the map like a real plotter. Up = +, OK = the fishing spot on the card, Down = -
  static const uint8_t bit[3] = { B_UP, B_OK, B_DOWN };
  for (int i = 0; i < 3; i++) {
    const int y = chY_ + 28 + i * 33, x = 207;
    const bool on = btn_ & bit[i];
    c.round(x, y, 29, 29, 6, t.casing);
    c.round(x + 1, y + 1, 27, 27, 5, on ? t.sel : t.bar);
    const Color f = on ? t.selInk : t.barInk;
    const int mx = x + 14, my = y + 14;
    if (i == 1) {
      static const int8_t body[] = { -5, 0, -1, -4, 4, -4, 10, 0, 4, 4, -1, 4 }, tail[] = { -4, 0, -10, -5, -10, 5 };
      c.shape(mx, my, 0, body, 6, 1, f); c.shape(mx, my, 0, tail, 3, 1, f);
      c.disc(mx + 5, my - 1, 1.2f, on ? t.sel : t.bar);
    } else { c.rect(mx - 7, my - 1, 15, 3, f); if (!i) c.rect(mx - 1, my - 7, 3, 15, f); }
  }
  c.noClip();
  drawCard(c);

  // navigation strip
  const int y = top();
  c.rect(0, y, SCR_W, 30, t.bar);
  c.rect(0, y, SCR_W, 1, t.barDim);
  Place to;
  const bool go = target(to), live = gps_.valid, mv = live && gps_.sogKnots >= 0.5f;
  char b[16] = "--";
  const char* un = "";
  Line v[4], l[4];
  if (live) { v[0].fmt("%.1f", uSpeed(gps_.sogKnots)); } else v[0].add("--");
  l[0].add(T_SOG).fmt(" %s", nSpeed());
  if (mv) v[1].fmt("%03d\xC2\xB0", (int)lroundf(gps_.cogDeg) % 360); else v[1].add("--");
  l[1].add(T_COG);
  if (hok && !fromGps) v[2].fmt("%03d\xC2\xB0", (int)lroundf(h) % 360); else v[2].add("--");
  l[2].add(T_HDG);
  const bool to1 = go || hasHome();
  const Place dst = go ? to : to1 ? home() : Place();
  if (live && to1) fDist(b, sizeof b, go && to.kind != PK_MOB ? route_.totalM() : distTo(dst), &un);
  v[3].add(b);
  if (go) l[3].add(T_TO_GO).fmt(" %s", un); else l[3].add(T_TO_HOME).fmt(" %s", un);
  static const int xs[4] = { 30, 87, 140, 203 }, ws[4] = { 60, 50, 50, 74 };
  for (int i = 0; i < 4; i++) {
    c.text(xs[i], y + 10, F18, t.barInk, v[i], AL_CENTER, ws[i]);
    c.text(xs[i], y + 24, F13, t.barDim, l[i], AL_CENTER, ws[i]);
  }
}

void Plotter::drawCheck(Canvas& c) {
  const Theme& t = th();
  c.clip(chX_, chY_, chW_, chH_);
  chartBase(c);
  chartOverlay(c, &pick_);
  c.noClip();
  int y = chY_ + chH_;
  const bool land = checkLand_ >= 0, out = checkOut_, bad = checkBad(), lim = checkLimit_ >= 0 && !land && !out, rock = lim || checkRocks_ > 0;
  Line l;
  if (out) l.add(T_CHECK_OUT);
  else if (land) l.add(T_CHECK_LAND);
  else if (lim) l.add(T_B_CROSSES).add(": ").add(gLimits.area(checkLimit_).name);
  else if (!checkLive_) l.add(T_CHECK_NOGPS);
  else if (rock) l.add(T_CHECK_ROCKS).fmt(": %d", checkRocks_);
  else l.add(T_CHECK_OK);
  const Color bg = bad ? t.crit : rock || !checkLive_ ? t.warn : t.ok, f = bad ? t.critInk : rock || !checkLive_ ? t.warnInk : t.okInk;
  c.rect(0, y, SCR_W, 28, bg);
  c.text(120, y + 14, F18, f, l, AL_CENTER, 230);
  y += 28;
  SpotView s;
  const int spot = pick_.kind == PK_FISH ? spotFind((float)pick_.lat, (float)pick_.lon) : -1;
  const bool fish = spot >= 0 && spotAt(spot, s);
  if (fish) drawSpotIcon(c, 18, y + 15, s.level, spotOld(spot), 1);
  c.text(fish ? 36 : 12, y + 14, F18, t.ink, placeName(pick_), AL_LEFT, fish ? 128 : 216);
  if (fish) c.text(234, y + 14, s.cell ? F18 : F13, t.ink, s.cell ? Line().fmt("%.1f%%", s.prob / 10.0f) : Line(T_NO_SCORE), AL_RIGHT, 66);
  char b[16] = "--";
  if (checkLive_) fDist(b, sizeof b, distTo(pick_));
  // time at the trip's own average, or 6 kt before there is one
  const TripStats& tr = gMarineFeatures.trip();
  const float kt = tr.movingSec > 600 && tr.avgSogKnots > 2 ? tr.avgSogKnots : 6;
  char d[16];
  fDur(d, sizeof d, (uint32_t)(distTo(pick_) / (kt * 0.51444f)));
  value(c, 45, y + 38, 88, b, T_DIST, F24);
  value(c, 118, y + 38, 58, checkLive_ ? Line().fmt("%03d\xC2\xB0", (int)lroundf(brgTo(pick_)) % 360) : Line("--"), T_BEARING, F24);
  value(c, 194, y + 38, 92, checkLive_ ? Line(d) : Line("--"), Line().fmt("h:mm, %.1f %s", uSpeed(kt), nSpeed()), F24);
  if (fish) {  // how old the prediction is, and the sea there
    const bool old = spotOld(spot);
    const SpotSafety safe = spotSafety(s.lat, s.lon);
    Line a;
    if (s.zone) a.add(old ? T_S_OLD : T_S_OFFICIAL); else { a.add(old ? T_S_OLD : T_S_PREDICTION).add(": "); spotAge(a); }
    if (old) c.rect(0, y + 67, SCR_W, 15, t.warn);
    c.text(120, y + 75, F13, old ? t.warnInk : t.mute, a, AL_CENTER, 230);
    if (safe >= SS_CAUTION) c.rect(0, y + 82, SCR_W, 15, t.warn);
    c.text(120, y + 90, F13, safe >= SS_CAUTION ? t.warnInk : t.mute, safetyText(safe), AL_CENTER, 230);
  }
  if (bad || route_.active()) c.text(120, 279, F13, t.ink, bad ? T_HOLD_ANYWAY : T_S_REPLACES, AL_CENTER, 232);
}

void Plotter::rowChartMenu(int i, Row& r) {
  static const Tx k[] = { T_EXPLORE, T_CENTRE, T_MARK, T_GO_HOME, T_NEXT_PT, T_STOP_ROUTE, T_LAYERS, T_ANCHOR, T_SPOTS };
  uint8_t o[10];
  menuCmds(o);
  r.a.add(k[o[i]]);
  r.more = o[i] == CM_LAYERS || o[i] == CM_SPOTS || o[i] == CM_ANCHOR;
  if (o[i] == CM_HOME && havePos_ && hasHome()) { char b[16]; fDist(b, sizeof b, distTo(home())); r.b.add(b); }
  if (o[i] == CM_ANCHOR) r.b.add(gMarineFeatures.anchor().active ? T_ON : T_OFF);
}

}  // namespace mui
