// Predicted fishing spots on the chart: markers, grouping, choosing one with the buttons, its details.
#include "ui.h"
#include <math.h>
#include <string.h>
#include "../nav_engine.h"

namespace mui {

constexpr int GROUP_PX = 30, GROUP_RING_PX = 36, SPOT_PAGES = 5;  // a marker is 28 pixels wide, a ringed one 40

static Tx levelName(uint8_t l) { return l == SL_HIGH ? T_LV_HIGH : l == SL_MED ? T_LV_MED : l == SL_LOW ? T_LV_LOW : l == SL_ZONE ? T_ZONE : T_S_NAMED; }
static Color levelColour(const Theme& t, uint8_t l) { return l == SL_HIGH ? t.spotHi : l == SL_MED ? t.spotMid : l == SL_LOW ? t.spotLow : l == SL_ZONE ? t.fish : t.gSwell; }

// ---------------------------------------------------------------- the list
// Spots whose centre is on land or off the chart cannot be gone to, so they are left out.
void Plotter::spotsChanged(bool fromSync) {
  nValid_ = 0;
  SpotView s;
  for (int i = 0; i < SPOT_MAX; i++)
    if (spotAt(i, s) && chartCovers(s.lat, s.lon) && !chartIsLand(s.lat, s.lon)) valid_[nValid_++] = (int16_t)i;
  if (fromSync) { notSaved_ = !saveSpots(); toast(notSaved_ ? T_S_NOT_SAVED : T_S_UPDATED, notSaved_ ? 2 : 1); }
  if (view_ == V_SPOTS) orderSpots(); else orderSpots(lat_, lon_);
  rec_ = -1; recDue_ = true;  // the indexes mean something else now
  updateRecommendation();
  if ((view_ == V_SPOT || view_ == V_SPOTS) && spotFind(selLat_, selLon_) < 0) { sel_ = false; open(V_CHART, true); }
  if (view_ == V_CHECK && pick_.kind == PK_FISH && spotFind((float)pick_.lat, (float)pick_.lon) < 0) open(V_CHART, true);
  if (view_ == V_PAN) underCross();
}
bool Plotter::spotShown(int i) const {
  SpotView s;
  return set_.showPfz && spotAt(i, s) && (set_.spotMask >> s.level & 1);
}
int Plotter::spotsShown() const {
  int n = 0;
  for (int k = 0; k < nValid_; k++) n += spotShown(valid_[k]);
  return n;
}
bool Plotter::spotOld(int i) const { return i >= ZONE_AT && i < NAMED_AT ? zonesOld(epoch_) : predictionOld(epoch_); }

// What Up and Down step through: only the nearest few, so a whole package never has to be scrolled.
// Predictions and zones are counted apart, or the many zones would push the predictions out.
// Fixed while exploring, so a spot cannot move under the cursor.
void Plotter::orderSpots() {
  float key[2 * NEAR_MAX];
  nOrder_ = 0;
  for (int g = 0; g < 2; g++) {
    const int from = nOrder_;
    for (int k = 0; k < nValid_; k++) {
      SpotView s;
      if (!spotShown(valid_[k]) || !spotAt(valid_[k], s) || s.cell != (g == 0)) continue;
      const float d = (float)NavMath::haversineDistanceMeters(refLat_, refLon_, s.lat, s.lon);
      int j = nOrder_;
      if (j == from + NEAR_MAX) { if (d >= key[j - 1]) continue; j--; } else nOrder_++;
      for (; j > from && key[j - 1] > d; j--) { key[j] = key[j - 1]; order_[j] = order_[j - 1]; }
      key[j] = d; order_[j] = valid_[k];
    }
  }
  for (int k = 0; set_.spotByScore && k < nOrder_; k++) {  // only cells have a score: the rest last
    SpotView s;
    spotAt(order_[k], s);
    key[k] = s.cell ? -1e3f * s.prob : 1e9f + key[k];
  }
  for (int k = 1; k < nOrder_; k++) {
    const float v = key[k];
    const int16_t i = order_[k];
    int j = k;
    for (; j > 0 && key[j - 1] > v; j--) { key[j] = key[j - 1]; order_[j] = order_[j - 1]; }
    key[j] = v; order_[j] = i;
  }
}
int Plotter::spotPos() const {
  const int i = spotChosen();
  if (i < 0) return -1;
  for (int k = 0; k < nOrder_; k++) if (order_[k] == i) return k;
  return -1;
}
void Plotter::selectSpot(int i) {
  SpotView s;
  if (!spotAt(i, s)) return;
  sel_ = true; selLat_ = s.lat; selLon_ = s.lon;
}

// ---------------------------------------------------------------- moving the map
// Choosing a spot moves and scales the map; the skipper's own view comes back afterwards.
void Plotter::beginSpots() {
  if (spotMode_) return;
  spotMode_ = true;
  keep_.follow = follow_; keep_.zoom = zoom_; keep_.lat = cLat_; keep_.lon = cLon_;
  if (follow_) { cLat_ = lat_; cLon_ = lon_; follow_ = false; }
}
void Plotter::endSpots() {
  if (!spotMode_) return;
  spotMode_ = false;
  follow_ = keep_.follow; zoom_ = keep_.zoom; cLat_ = keep_.lat; cLon_ = keep_.lon;
}
// Keeps both the spot and the boat on screen. The view is left alone when it already shows both.
void Plotter::fitSpot(bool force) {
  const int h = (view_ == V_SPOT ? DETAIL_Y : PANEL_Y) - top();
  const float w2 = SCR_W / 2 - 26, h2 = h / 2.0f - 24, kx = 105.6f, ky = 110.57f;
  if (!force) {
    auto in = [&](double la, double lo) { const float z = kZoom[zoom_]; return fabs(lo - cLon_) * kx * z < w2 && fabs(la - cLat_) * ky * z < h2; };
    if (in(selLat_, selLon_) && (!havePos_ || in(lat_, lon_))) return;
  }
  const float dx = havePos_ ? (float)fabs(lon_ - selLon_) * kx / 2 : 0, dy = havePos_ ? (float)fabs(lat_ - selLat_) * ky / 2 : 0;
  int z = havePos_ ? 3 : 5;
  while (z < ZOOMS - 1 && (dx * kZoom[z] > w2 || dy * kZoom[z] > h2)) z++;
  const bool both = havePos_ && dx * kZoom[z] <= w2 && dy * kZoom[z] <= h2;
  zoom_ = (uint8_t)z;
  cLat_ = both ? (lat_ + selLat_) / 2 : selLat_;
  cLon_ = both ? (lon_ + selLon_) / 2 : selLon_;
}
// Marker to marker. Always one step above the chart, so Back ends exploring.
void Plotter::explore(bool next) {
  if (gps_.valid || follow_) orderSpots(lat_, lon_); else orderSpots(cLat_, cLon_);
  if (!nOrder_) { open(V_CHART_MENU); toast(T_NO_SPOTS, 2); return; }
  depth_ = 0; view_ = V_CHART;
  const bool on = spotMode_;  // already exploring: carry on from here, otherwise start with the closest
  beginSpots();
  const int at = spotPos(), first = next && at == 0 && nOrder_ > 1 ? 1 : 0;
  if (at < 0 || (next && !on)) selectSpot(order_[first]); else if (next) selectSpot(order_[(at + 1) % nOrder_]);
  open(V_SPOTS);
  fitSpot(false);
}
// A selected spot always goes through the confirmation screen.
void Plotter::pickSpot(int i) {
  SpotView s;
  if (!spotAt(i, s)) return;
  selectSpot(i);
  if (goingToSpot()) { openSpot(i); return; }
  pick_ = Place();
  pick_.lat = s.lat; pick_.lon = s.lon; pick_.kind = PK_FISH;
  open(V_CHECK);
}
// Exploring has two ways to move: from marker to marker, or the map under a cross. Holding OK changes over.
void Plotter::crossMode(bool on) {
  if (on) {
    if (sel_) { cLat_ = selLat_; cLon_ = selLon_; }
    panEW_ = false;
    view_ = V_PAN;
    underCross();
    return;
  }
  orderSpots(cLat_, cLon_);  // nearby now means near the cross
  if (!nOrder_) { panEW_ = false; return; }
  if (spotPos() < 0) selectSpot(order_[0]);
  view_ = V_SPOTS;
  fitSpot(false);
}
// The marker under the cross becomes the chosen one; on open water nothing is.
void Plotter::underCross() {
  const float z = kZoom[zoom_];
  float best = 22;  // pixels
  int hit = -1;
  for (int k = 0; k < nValid_; k++) {
    SpotView s;
    if (!spotShown(valid_[k]) || !spotAt(valid_[k], s)) continue;
    const float d = hypotf((float)(s.lon - cLon_) * 105.6f * z, (float)(s.lat - cLat_) * 110.57f * z);
    if (d < best) { best = d; hit = valid_[k]; }
  }
  sel_ = false;
  if (hit >= 0) selectSpot(hit);
}
void Plotter::panKey(Key k) {
  if (k == K_OK_HOLD) { if (panEW_) crossMode(false); else panEW_ = true; return; }
  if (k == K_OK) {
    if (sel_) { pickSpot(spotChosen()); return; }
    pick_ = Place();
    pick_.lat = cLat_; pick_.lon = cLon_; pick_.kind = PK_MAP;
    rebuildPlaces();
    for (int i = 0; i < listN_; i++) {  // a mark or harbour under the cross
      if (list_[i].kind != PK_HARBOUR && list_[i].kind != PK_MARK) continue;
      if (NavMath::haversineDistanceMeters(cLat_, cLon_, list_[i].lat, list_[i].lon) < 10 / kZoom[zoom_] * 1000) { pick_ = list_[i]; break; }
    }
    open(V_ACT);
    return;
  }
  const double m = (k == K_UP ? -24 : 24) / kZoom[zoom_] * 1000;  // 24 px per press
  if (panEW_) cLon_ += m / (111320.0 * cos(cLat_ * 0.01745329)); else cLat_ -= m / 110570.0;
  cLat_ = fmin(CH_LAT1, fmax(CH_LAT0, cLat_));
  cLon_ = fmin(CH_LON1, fmax(CH_WEST, cLon_));
  underCross();
}
void Plotter::openSpot(int i) {
  beginSpots();
  selectSpot(i);
  saveSpotChoice();
  open(V_SPOT);
  fitSpot(true);
}
void Plotter::spotKey(Key k) {
  const int step = k == K_UP ? -1 : k == K_DOWN ? 1 : 0;
  if (view_ == V_SPOTS) {
    if (k == K_OK_HOLD) { crossMode(true); return; }
    if (!nOrder_) return;
    const int at = spotPos();
    if (step) { selectSpot(order_[at < 0 ? 0 : (at + step + nOrder_) % nOrder_]); fitSpot(false); }
    if (k == K_OK) pickSpot(spotChosen());
    return;
  }
  int16_t& cur = cur_[V_SPOT];
  cur = (int16_t)((cur + step + SPOT_PAGES) % SPOT_PAGES);
  if (k != K_OK || spotChosen() < 0) return;
  if (goingToSpot()) { confirm_ = CF_STOP; open(V_CONFIRM); return; }
  if (depth_ && stack_[depth_ - 1] == V_CHECK) back(); else pickSpot(spotChosen());
}
bool Plotter::goingToSpot() const {
  if (!route_.active() || !sel_) return false;
  const Place& p = route_.target();
  return p.kind == PK_FISH && fabs(p.lat - selLat_) < 1e-4 && fabs(p.lon - selLon_) < 1e-4;
}
Line Plotter::spotName(float lat, float lon) const {
  const int i = spotFind(lat, lon);
  SpotView s;
  if (i >= 0 && spotAt(i, s) && !s.cell) return Line(s.name);
  char b[16];
  spotId(lat, lon, b, sizeof b);
  return Line(T_SPOT).fmt(" %s", b);
}

// ---------------------------------------------------------------- markers
// Markers that would touch become one with a count. The chosen spot always leads its own group.
void Plotter::spotMarks() {
  nMark_ = 0;
  if (!set_.showPfz && !spotMode_) return;
  // On the plain chart only a destination is ringed, so an old choice cannot be taken for the recommendation.
  const int sel = spotMode_ ? spotChosen() : ringed(), rec = recState_ == RS_OK ? rec_ : -1;
  for (int k = -2; k < nValid_; k++) {
    const int i = k == -2 ? sel : k == -1 ? rec : valid_[k];
    if (i < 0 || (k >= -1 && i == sel) || (k >= 0 && i == rec) || (!spotShown(i) && !(k == -2 && spotMode_))) continue;
    SpotView s;
    float x, y;
    if (!spotAt(i, s)) continue;
    project(s.lat, s.lon, x, y);
    if (x < chX_ - 60 || x > chX_ + chW_ + 60 || y < chY_ - 60 || y > chY_ + chH_ + 60) continue;
    int j = 0;
    for (; j < nMark_; j++) {
      const float lim = mark_[j].sel || mark_[j].rec ? GROUP_RING_PX : GROUP_PX;
      if (fabsf(mark_[j].x - x) < lim && fabsf(mark_[j].y - y) < lim) break;
    }
    if (j < nMark_) { mark_[j].n++; mark_[j].rec |= i == rec; continue; }
    const SpotMark m = { (int16_t)lroundf(x), (int16_t)lroundf(y), (int16_t)i, 1, spotOld(i), i == sel, i == rec };
    mark_[nMark_++] = m;
  }
}
// Old predictions are hollow: a coloured outline around the background colour. Shape repeats the level,
// so it does not depend on colour (red night mode, bright sun, colour blindness).
void Plotter::drawSpotIcon(Canvas& c, int x, int y, uint8_t level, bool old, int n) const {
  static const int8_t dia[] = { 0, -12, 12, 0, 0, 12, -12, 0 }, hex[] = { -6, -10, 6, -10, 12, 0, 6, 10, -6, 10, -12, 0 }, home[] = { 0, -13, 12, -3, 8, 11, -8, 11, -12, -3 };
  static const int8_t body[] = { -4, 0, -1, -3, 3, -3, 7, 0, 3, 3, -1, 3 }, tail[] = { -3, 0, -7, -4, -7, 4 };
  if (!c.sees(y - 14, 28)) return;
  const Theme& t = th();
  const Color lv = levelColour(t, level), in = old ? t.casing : lv, f = old ? (level <= SL_MED ? t.ink : lv) : level <= SL_MED ? t.bar : t.casing;
  if (level == SL_HIGH) {
    c.disc(x, y, 12, t.casing); c.disc(x, y, 11, lv);
    if (old) c.disc(x, y, 8.6f, in);
  } else if (level == SL_MED) {
    c.round(x - 11, y - 11, 22, 22, 4, t.casing); c.round(x - 10, y - 10, 20, 20, 3, lv);
    if (old) c.round(x - 7, y - 7, 14, 14, 2, in);
  } else {
    const int8_t* p = level == SL_LOW ? dia : level == SL_ZONE ? hex : home;
    const int np = level == SL_LOW ? 4 : level == SL_ZONE ? 6 : 5;
    c.shape(x, y, 0, p, np, 1.1f, level == SL_LOW ? t.ink : t.casing);  // light blue on water needs a strong edge
    c.shape(x, y, 0, p, np, 0.94f, lv);
    if (old) c.shape(x, y, 0, p, np, 0.7f, in);
  }
  if (n > 1) { c.text(x, y, F15, f, Line().fmt("%d", n), AL_CENTER); return; }
  const float k = level == SL_LOW ? 0.75f : old ? 0.9f : 1;
  c.shape(x, y, 0, body, 6, k, f);
  c.shape(x, y, 0, tail, 3, k, f);
}
// Every prediction speaks for a whole square of the model's 0.25 degree grid, so that square is what is
// drawn: all of them, also those whose centre is on land. Dashed = old.
// Called before the land is painted, so the land hides the part of a square that is not sea.
void Plotter::drawSpotCells(Canvas& c) {
  const Theme& t = th();
  SpotView s;
  float x, y, u, v;
  const int ch = spotMode_ ? spotChosen() : ringed();
  if (set_.showPfz && set_.spotGrid) {
  const bool old = predictionOld(epoch_);
  // neighbours share one line; the higher level is drawn last and keeps it
  for (int lv = SL_LOW; lv <= SL_HIGH; lv++) for (int i = 0; i < gMarineStore.cellCount; i++) {
    if (!spotShown(i) || !spotAt(i, s) || s.level != lv) continue;
    project(s.lat + 0.125, s.lon - 0.125, x, y);
    project(s.lat - 0.125, s.lon + 0.125, u, v);
    x = fmaxf(x, chX_ - 4); y = fmaxf(y, chY_ - 4); u = fminf(u, chX_ + chW_ + 4); v = fminf(v, chY_ + chH_ + 4);
    if (x >= u || y >= v || !c.sees((int)y - 1, (int)(v - y) + 3)) continue;
    const Color k = levelColour(t, s.level);
    c.blend((int)lroundf(x), (int)lroundf(y), (int)lroundf(u - x), (int)lroundf(v - y), k, s.level == SL_HIGH ? 4 : s.level == SL_MED ? 2 : 1);
    if (ppk_ < 0.7f) continue;  // too small for an outline
    if (old) { c.dash(x, y, u, y, 1.4f, 4, 4, k); c.dash(x, v, u, v, 1.4f, 4, 4, k); c.dash(x, y, x, v, 1.4f, 4, 4, k); c.dash(u, y, u, v, 1.4f, 4, 4, k); }
    else { c.line(x, y, u, y, 1.4f, k); c.line(x, v, u, v, 1.4f, k); c.line(x, y, x, v, 1.4f, k); c.line(u, y, u, v, 1.4f, k); }
  }
  }
  // the area the chosen prediction speaks for: the model works in 0.25 degree squares
  if (ppk_ > 0.7f && ch >= 0 && (spotMode_ || spotShown(ch)) && spotAt(ch, s) && s.cell) {
    project(s.lat + 0.125, s.lon - 0.125, x, y);
    project(s.lat - 0.125, s.lon + 0.125, u, v);
    x = fmaxf(x, chX_ - 8); y = fmaxf(y, chY_ - 8); u = fminf(u, chX_ + chW_ + 8); v = fminf(v, chY_ + chH_ + 8);
    if (x < u && y < v) {
      c.dash(x, y, u, y, 2, 6, 4, t.ink); c.dash(x, v, u, v, 2, 6, 4, t.ink);
      c.dash(x, y, x, v, 2, 6, 4, t.ink); c.dash(u, y, u, v, 2, 6, 4, t.ink);
    }
  }
}
void Plotter::drawSpotMarks(Canvas& c) {
  const Theme& t = th();
  SpotView s;
  for (int k = nMark_ - 1; k >= 0; k--) {
    const SpotMark& m = mark_[k];
    if (!spotAt(m.i, s) || !c.sees(m.y - 24, 46)) continue;
    if (m.sel) {
      c.ring(m.x, m.y, 12, 19, t.bar);
      c.ring(m.x, m.y, 13.5f, 17.5f, t.spotSel);
      drawSpotIcon(c, m.x, m.y, s.level, m.old, 1);
      if (m.n > 1) { c.round(m.x + 8, m.y - 22, 22, 15, 5, t.bar); c.text(m.x + 19, m.y - 14, F13, t.barInk, Line().fmt("+%d", m.n - 1), AL_CENTER); }
    } else {
      if (m.rec) { c.ring(m.x, m.y, 12, 20, t.bar); c.ring(m.x, m.y, 13.5f, 18.5f, t.barInk); }
      drawSpotIcon(c, m.x, m.y, s.level, m.old, m.n);
    }
    if (m.rec) drawStar(c, m.x - 13, m.y - 13);
  }
}
// The spot the route goes to, or -1.
int Plotter::ringed() const { return route_.active() && route_.target().kind == PK_FISH ? spotFind((float)route_.target().lat, (float)route_.target().lon) : -1; }
// "Prediction: 24 d ago" at the top of the chart: what is shown is always a stored copy.
void Plotter::spotAgeChip(Canvas& c) {
  if (!set_.showPfz || !nValid_ || !c.sees(chY_, 20)) return;
  if (cardTop() < 286 && !onTrip() && recState_ == RS_OK && rec_ < ZONE_AT) return;  // the card says it
  const Theme& t = th();
  const bool old = predictionOld(epoch_);
  Line l(T_S_PREDICTION);
  l.add(": ");
  spotAge(l);
  const int w = l.width(F13) > 142 ? 150 : l.width(F13) + 10, x = view_ == V_CHART ? 48 : 4;
  c.round(x, chY_ + 3, w, 16, 4, old ? t.warn : t.bar);
  c.text(x + w / 2, chY_ + 11, F13, old ? t.warnInk : t.barInk, l, AL_CENTER, w - 4);
}
void Plotter::spotAge(Line& l) const {
  const uint32_t at = gMarineStore.meta.predictedAt;
  if (!epoch_ || !at || epoch_ + 86400u < at) l.add(T_S_AGE_UNK);
  else ageText(l, epoch_ > at ? epoch_ - at : 0);
}

// ---------------------------------------------------------------- panels
static void dateText(Line& l, uint32_t e) {
  if (!e) { l.add(T_NA); return; }
  int y, mo, d, h, mi;
  civil(e, y, mo, d, h, mi);
  l.fmt("%d %s %d", d, monthNames()[mo - 1], y);
}
static const char* from8(float deg) {
  static const char* const k[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
  return k[(int)(deg / 45 + 0.5f) & 7];
}

// Below the map while exploring: the chosen marker, or the water under the cross.
void Plotter::drawExplorePanel(Canvas& c) {
  const Theme& t = th();
  const int y = PANEL_Y;
  c.rect(0, y, SCR_W, 286 - y, t.bg);
  c.rect(0, y, SCR_W, 2, t.ink);
  c.text(120, y + 61, F13, t.ink, view_ == V_SPOTS ? T_HOLD_CROSS : panEW_ ? T_HOLD_JUMP : T_HOLD_EW, AL_CENTER, 232);
  auto where = [&](double lat, double lon) {
    Place p;
    char b[16];
    p.lat = lat; p.lon = lon;
    if (!gps_.valid) return Line(T_NEED_GPS);
    fDist(b, sizeof b, distTo(p));
    return Line(b).fmt("   %03d\xC2\xB0", (int)lroundf(brgTo(p)) % 360);
  };
  const int i = spotChosen();
  SpotView s;
  if (i < 0 || !spotAt(i, s)) {
    if (view_ == V_SPOTS) { c.text(120, y + 29, F18, t.ink, T_NO_SPOTS, AL_CENTER, 226); return; }
    int lo, hi;
    Line d(T_LAND);
    if (chartDepthBand(cLat_, cLon_, lo, hi)) d = hi ? Line().fmt("%.0f\xE2\x80\x93%.0f %s", uDepth(lo), uDepth(hi), nDepth()) : Line().fmt(">%.0f %s", uDepth(lo), nDepth());
    c.text(8, y + 12, F18, t.ink, T_MAP_POINT, AL_LEFT, 124);
    c.text(234, y + 12, F18, t.ink, d, AL_RIGHT, 92);
    c.text(8, y + 29, F18, t.ink, where(cLat_, cLon_), AL_LEFT, 224);
    c.text(8, y + 46, F13, t.mute, Line().fmt("%.3f\xC2\xB0N  %.3f\xC2\xB0" "E", cLat_, cLon_), AL_LEFT, 224);
    return;
  }
  const bool old = spotOld(i);
  const int at = spotPos();
  drawSpotIcon(c, 18, y + 20, s.level, old, 1);
  if (i == rec_) drawStar(c, 28, y + 10);
  Line name = spotName(s.lat, s.lon);
  if (s.cell) name.add(": ").add(levelName(s.level));
  c.text(40, y + 12, F18, t.ink, name, AL_LEFT, 146);
  if (view_ == V_SPOTS && at >= 0) c.text(234, y + 12, F15, t.mute, Line().fmt("%d/%d", at + 1, nOrder_), AL_RIGHT, 46);
  c.text(40, y + 29, F18, t.ink, where(s.lat, s.lon), AL_LEFT, 112);
  if (!s.cell) c.text(234, y + 29, F13, t.mute, levelName(s.level), AL_RIGHT, 78);
  else c.text(234, y + 29, F18, t.ink, Line().fmt("%.1f%%", s.prob / 10.0f), AL_RIGHT, 66);
  Line l;
  if (s.zone) { l.add(old ? T_S_OLD : T_S_UNTIL).add(": "); dateText(l, gMarineStore.meta.pfzUntil); }
  else { l.add(old ? T_S_OLD : T_S_PREDICTED).add(": "); spotAge(l); }
  if (old) c.rect(0, y + 38, SCR_W, 15, t.warn);
  c.text(120, y + 46, F13, old ? t.warnInk : t.mute, l, AL_CENTER, 230);
}

// Satellite chlorophyll of one model square, with the day the satellite saw it.
Line Plotter::chlText(int cell, bool date) const {
  if (cell < 0 || cell >= gMarineStore.cellCount || gMarineStore.cells[cell].chlX100 == CHL_UNKNOWN) return Line(T_NA);
  const int v = gMarineStore.cells[cell].chlX100;
  Line l = v >= 1000 ? Line(">10 mg/m3") : Line().fmt("%.*f mg/m3", v < 100 ? 2 : 1, v / 100.0f);  // the picture it comes from stops at 10
  if (date && gMarineStore.meta.chlAt) { int y, mo, d, h, mi; civil(gMarineStore.meta.chlAt, y, mo, d, h, mi); l.fmt(", %d %s", d, monthNames()[mo - 1]); }
  return l;
}
int Plotter::cellAround(double lat, double lon) const {
  for (int i = 0; i < gMarineStore.cellCount; i++) if (fabs(gMarineStore.cells[i].lat - lat) <= 0.125 && fabs(gMarineStore.cells[i].lon - lon) <= 0.125) return i;
  return -1;
}

void Plotter::drawSpotDetail(Canvas& c) {
  const Theme& t = th();
  const int i = spotChosen();
  SpotView s;
  c.rect(0, DETAIL_Y, SCR_W, 286 - DETAIL_Y, t.bg);
  if (!spotAt(i, s)) return;
  const bool old = spotOld(i);
  const int page = cur_[V_SPOT];
  static const Tx title[SPOT_PAGES] = { T_SPOT, T_S_PREDICTION, T_S_WATER, T_WEATHER, T_S_SOURCE };
  c.rect(0, DETAIL_Y, SCR_W, 24, t.bar);
  drawSpotIcon(c, 15, DETAIL_Y + 12, s.level, old, 1);
  Line name = spotName(s.lat, s.lon);
  if (s.cell) name.add(": ").add(levelName(s.level));
  c.text(31, DETAIL_Y + 12, F18, t.barInk, name, AL_LEFT, 122);
  c.text(234, DETAIL_Y + 12, F13, t.barInk, Line(title[page]).fmt("  %d/%d", page + 1, SPOT_PAGES), AL_RIGHT, 80);

  int y = DETAIL_Y + 32;
  auto row = [&](const Line& a, const Line& b, bool warn = false) {
    const int lw = (int)fminf(116, a.width(F13));
    if (warn) c.rect(0, y - 7, SCR_W, 14, t.warn);
    c.text(8, y, F13, warn ? t.warnInk : t.mute, a, AL_LEFT, 116);
    c.text(232, y, F15, warn ? t.warnInk : t.ink, b, AL_RIGHT, 216 - lw);
    y += 14;
  };
  Place p;
  p.lat = s.lat; p.lon = s.lon;
  const SpotMeta& m = gMarineStore.meta;
  if (page == 0) {
    Line d("--"), q("--"), pr(T_NA), hb(T_NA);
    if (gps_.valid) {
      char b[16];
      fDist(b, sizeof b, distTo(p));
      d = Line(b);
      q = Line().fmt("%03d\xC2\xB0", (int)lroundf(brgTo(p)) % 360);
    }
    if (s.cell) pr = Line().fmt("%.1f%%", s.prob / 10.0f);
    if (s.cell && s.hab != HAB_UNKNOWN) hb = Line().fmt("%d / 100", s.hab);
    row(T_DIST, d);
    row(T_BEARING, q);
    row(T_S_ACTIVITY, pr);
    row(T_S_HABITAT, hb);
    row(T_POSITION, Line().fmt("%.3f\xC2\xB0N  %.3f\xC2\xB0" "E", s.lat, s.lon));
    if (!gps_.valid) row(everFix_ ? T_GPS_LOST : T_GPS_SEARCH, T_NEED_GPS, true);  // no distance from an old position
  } else if (page == 1) {
    // the model gives none of the first three: N/A is the honest answer
    row(T_S_CONF, T_NA);
    row(T_S_TIME, T_NA);
    row(T_S_SPECIES, T_NA);
    Line d, a, l;
    dateText(d, s.zone ? m.pfzIssued : m.predictedAt);
    row(T_S_PREDICTED, d);
    if (s.zone) dateText(a, m.pfzUntil); else spotAge(a);
    row(old ? T_S_OLD : s.zone ? T_S_UNTIL : T_S_AGE, a, old);
    if (!m.synced) l.add(T_S_BUILTIN);
    else if (epoch_ && m.syncedAt) ageText(l, epoch_ > m.syncedAt ? epoch_ - m.syncedAt : 0);
    else l.add("--");
    row(T_LAST_SYNC, l);
  } else if (page == 4) {  // where this comes from, exactly as the server sent it
    const RuntimeNamedSpot* q = namedAt(s.lat, s.lon);
    Line kind, yr(T_NA), co(T_NA), id(T_NA), dp(T_NA);
    if (s.zone) kind.add(T_S_OFFICIAL);
    else if (!strcmp(m.mode, "seasonal_climatology")) kind.add(T_S_SEASONAL);
    else if (strstr(m.mode, "daily") || strstr(m.mode, "operational")) kind.add(T_S_DAILY);
    else kind.add(m.mode[0] ? m.mode : "--");
    if (s.cell) {
      const RuntimePhase4Cell& k = gMarineStore.cells[i];
      char b[16];
      fDist(b, sizeof b, k.distKmX10 * 100.0f);
      if (k.distKmX10) co = Line(b);
      if (k.consistencyYears) yr = Line().fmt("%d / 5", k.consistencyYears);  // the server sends 0 when it does not know
    }
    if (q && q->id[0]) id = Line(q->id);
    if (q && q->depthM > 0) dp = Line().fmt("%.0f %s", uDepth(q->depthM), nDepth());
    row(T_S_KIND, kind);
    row(T_S_MODEL, s.zone ? "INCOIS" : m.model[0] ? m.model : "--");
    row(T_S_YEARS, yr);
    row(T_S_COAST, co);
    row(T_S_SRV_ID, id);
    row(T_S_SRV_DEPTH, dp);
  } else {
    gWx.setPlace(s.lat, s.lon);  // the forecast point nearest the spot, not the boat
    float v, w;
    if (page == 2) {
      Line sst(T_NA), dp(T_NA), cu(T_NA), at(T_NA);
      if (wxv(WX_SST, v)) sst = Line().fmt("%.1f %s", uTemp(v), nTemp());
      int lo, hi;
      if (chartDepthBand(s.lat, s.lon, lo, hi)) dp = hi ? Line().fmt("%.0f\xE2\x80\x93%.0f %s", uDepth(lo), uDepth(hi), nDepth()) : Line().fmt(">%.0f %s", uDepth(lo), nDepth());
      if (wxv(WX_CUR, v)) cu = Line().fmt("%.1f %s", uSpeed(v), nSpeed());
      if (wxv(WX_CUR, v) && wxv(WX_CURD, w)) cu.add(", ").add(T_TOWARDS).fmt(" %03d\xC2\xB0", (int)lroundf(w) % 360);
      if (gWx.has()) {
        const WxPack::District& q = gWx.pack().d[gWx.district()];
        char b[16];
        fDist(b, sizeof b, (float)NavMath::haversineDistanceMeters(s.lat, s.lon, q.lat, q.lon));
        at = Line(q.name).fmt(", %s", b);
      }
      row(T_S_SST, sst);
      row(T_S_MEASURED, T_NA);  // a probe only knows the water at the boat
      row(T_DEPTH, dp);
      row(T_CURRENT, cu);
      row(T_S_CHL, chlText(s.cell ? i : -1, true));
      row(T_S_FC_AT, at);
    } else {
      Line wi(T_NA), gu(T_NA), wa(T_NA), ft(T_NA), up;
      if (wxv(WX_WIND, v)) { wi = Line().fmt("%.0f %s", uSpeed(v), nSpeed()); if (wxv(WX_WDIR, w)) wi.fmt(", %03d\xC2\xB0 %s", (int)lroundf(w) % 360, from8(w)); }
      if (wxv(WX_GUST, v)) gu = Line().fmt("%.0f %s", uSpeed(v), nSpeed());
      if (wxv(WX_WAVE, v)) { wa = Line().fmt("%.1f m", v); if (wxv(WX_WPER, w)) wa.fmt(", %.0f s", w); }
      const WarnLevel g = gWx.warning(epoch_);
      const bool danger = g == WARN_SEVERE || g == WARN_CAUTION;
      const uint32_t e = wxTime();
      if (e && gWx.covers(e)) { char b[8]; fClock(b, sizeof b, e - (e - gWx.pack().t0) % 3600); ft = Line(); dateText(ft, e); ft.fmt(", %s", b); }
      if (gWx.has() && epoch_) ageText(up, gWx.ageSec(epoch_)); else up.add(gWx.has() ? "--" : "\xE2\x80\x93");
      row(T_WIND, wi);
      row(T_GUSTS, gu);
      row(T_WAVES, wa);
      row(T_S_WARNING, danger ? T_A_OFFICIAL : g == WARN_NONE ? T_S_NONE_W : T_NOT_CHECKED, danger);
      row(T_S_FC_TIME, ft);
      if (!gWx.has()) row(T_UPDATED, T_NEVER, true);
      else { if (wxOld()) up.add(", ").add(T_SRC_OLD); row(T_UPDATED, up, wxOld()); }
    }
    gWx.setPlace(lat_, lon_);
  }
  const bool going = goingToSpot();
  c.round(4, 265, 232, 20, 5, going ? t.crit : t.route);
  c.text(120, 275, F18, going ? t.critInk : t.casing, Line("OK: ").add(going ? T_STOP_GOING : T_GO_SPOT), AL_CENTER, 222);
}

// ---------------------------------------------------------------- filters
enum { SF_SHOW, SF_HIGH, SF_MED, SF_LOW, SF_ZONE, SF_ALL, SF_NAMES, SF_SCORES, SF_ORDER, SF_NAMED, SF_GRID, SF_COUNT };
int Plotter::spotRows() const { return SF_COUNT; }
void Plotter::rowSpotSet(int i, Row& r) {
  static const Tx k[SF_COUNT] = { T_SPOTS, T_LV_HIGH, T_LV_MED, T_LV_LOW, T_ZONE, T_S_ALL, T_S_NAMES, T_S_SCORES, T_S_ORDER, T_S_NAMED, T_S_GRID };
  static const uint8_t lev[4] = { SL_HIGH, SL_MED, SL_LOW, SL_ZONE };
  const int lv = i == SF_NAMED ? SL_NAMED : i >= SF_HIGH && i <= SF_ZONE ? lev[i - SF_HIGH] : -1;
  r.a.add(k[i]);
  if (lv >= 0) {
    int n = 0;
    SpotView s;
    for (int j = 0; j < nValid_; j++) if (spotAt(valid_[j], s) && s.level == lv) n++;
    r.b.add(set_.spotMask >> lv & 1 ? T_ON : T_OFF).fmt("  (%d)", n);
  }
  if (i == SF_SHOW) r.b.add(set_.showPfz ? T_ON : T_OFF);
  if (i == SF_GRID) r.b.add(set_.spotGrid ? T_ON : T_OFF);
  if (i == SF_ALL && set_.showPfz && set_.spotMask == 31) r.b.add(T_ON);
  if (i == SF_NAMES) r.b.add(set_.spotNames ? T_ON : T_OFF);
  if (i == SF_SCORES) r.b.add(set_.spotScores ? T_ON : T_OFF);
  if (i == SF_ORDER) r.b.add(set_.spotByScore ? T_S_BY_SCORE : T_S_BY_DIST);
}
void Plotter::spotSetKey(int i) {
  switch (i) {
    case SF_SHOW: set_.showPfz = !set_.showPfz; break;
    case SF_HIGH: set_.spotMask ^= 1 << SL_HIGH; break;
    case SF_MED: set_.spotMask ^= 1 << SL_MED; break;
    case SF_LOW: set_.spotMask ^= 1 << SL_LOW; break;
    case SF_ZONE: set_.spotMask ^= 1 << SL_ZONE; break;
    case SF_ALL: set_.showPfz = true; set_.spotMask = 31; break;
    case SF_NAMED: set_.spotMask ^= 1 << SL_NAMED; break;
    case SF_GRID: set_.spotGrid = !set_.spotGrid; break;
    case SF_NAMES: set_.spotNames = !set_.spotNames; break;
    case SF_SCORES: set_.spotScores = !set_.spotScores; break;
    case SF_ORDER: set_.spotByScore = !set_.spotByScore; break;
  }
  changed();
  orderSpots();
  if (spotMode_ && nOrder_ && spotPos() < 0) { selectSpot(order_[0]); fitSpot(false); }
}

}  // namespace mui
