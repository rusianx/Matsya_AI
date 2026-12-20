// The recommended fishing spot: choosing it, its card under the chart, its mark on the map.
#include "ui.h"
#include "../nav_engine.h"

namespace mui {

static const RankWeights kRank;
constexpr uint32_t REC_EVERY_MS = 60000;  // dates and the forecast hour move on
constexpr float REC_MOVE_M = 250;

// Waves and wind: the highest of the next six hours at the forecast point nearest the spot.
SpotSafety Plotter::spotSafety(double lat, double lon) const {
  if (gLimits.zoneAt(lat, lon) >= 0) return SS_MPA;
  const WarnLevel g = gWx.warning(epoch_);
  if (g == WARN_SEVERE) return SS_OFFICIAL;
  if (wxOld()) return SS_UNKNOWN;
  gWx.setPlace(lat, lon);
  const WxStat wv = gWx.stat(WX_WAVE, epoch_, 0, 6), wd = gWx.stat(WX_WIND, epoch_, 0, 6);
  gWx.setPlace(lat_, lon_);
  if (wv.ok && wv.hi > set_.maxWaveM) return SS_WAVE;
  if (wd.ok && wd.hi > set_.maxWindKnots) return SS_WIND;
  return g == WARN_CAUTION ? SS_CAUTION : wv.ok && wd.ok ? SS_OK : SS_UNKNOWN;
}
Line Plotter::safetyText(SpotSafety s) const {
  if (s == SS_OK || s == SS_UNKNOWN) return Line(T_SEA_WIND).add(": ").add(s == SS_OK ? T_WITHIN : T_NOT_CHECKED);
  return Line(s == SS_WAVE ? T_A_WAVE : s == SS_WIND ? T_A_WIND : s == SS_MPA ? T_A_MPA : T_A_OFFICIAL);
}
// Metres to the first land on the straight line there, or -1. Harbours sit on the shore, so land in the
// first 300 m and the last 1.5 km is the harbour itself.
float Plotter::landOnWay(double lat, double lon) const {
  const double d = fmax(1, NavMath::haversineDistanceMeters(lat_, lon_, lat, lon)), f0 = 300 / d, f1 = 1 - 1500 / d;
  if (f1 <= f0) return -1;
  const GeoPt p = { lat_ + (lat - lat_) * f0, lon_ + (lon - lon_) * f0 }, q = { lat_ + (lat - lat_) * f1, lon_ + (lon - lon_) * f1 };
  return chartLandHit(p, q);
}

// Runs when something changed, not on every frame.
void Plotter::updateRecommendation() {
  const bool live = gps_.valid;
  const bool moved = live && NavMath::haversineDistanceMeters(lat_, lon_, recAtLat_, recAtLon_) > REC_MOVE_M;
  if (!recDue_ && live == recLive_ && (epoch_ != 0) == recClock_ && !moved && ms_ - recMs_ < REC_EVERY_MS) return;
  recDue_ = false; recLive_ = live; recClock_ = epoch_ != 0; recMs_ = ms_; recAtLat_ = lat_; recAtLon_ = lon_;
  recRuns_++;
  const int was = rec_;
  rec_ = -1;
  if (!spotsShown()) { recState_ = RS_EMPTY; return; }
  if (!live) { recState_ = RS_NO_GPS; return; }  // without a position nothing is "nearest"

  uint16_t top = 0;
  for (int i = 0; i < gMarineStore.cellCount; i++) if (gMarineStore.cells[i].probTenths > top) top = gMarineStore.cells[i].probTenths;
  bool old = false;
  float unsafeKm = 1e9f;
  for (int pass = 0; pass < 2 && rec_ < 0; pass++) {  // predictions first; places without a score only if there are none
    struct { int16_t i; bool checked; float v; } best[8];
    int n = 0;
    for (int k = 0; k < nValid_; k++) {
      const int i = valid_[k];
      SpotView s;
      if (!spotShown(i) || !spotAt(i, s) || s.cell != (pass == 0)) continue;
      if (s.cell && gMarineStore.cells[i].tier < kRank.minTier) continue;
      const float km = (float)NavMath::haversineDistanceMeters(lat_, lon_, s.lat, s.lon) / 1000;
      float v = rankScore(kRank, s.cell ? (top ? (float)s.prob / top : 0) : 1, km);
      if (v <= 0) continue;
      if (spotOld(i)) { old = true; continue; }
      const SpotSafety safe = spotSafety(s.lat, s.lon);
      if (safe >= SS_WAVE) { if (km < unsafeKm) { unsafeKm = km; recWhy_ = safe; } continue; }
      if (i == was) v *= kRank.keep;  // so two equal spots do not take turns
      int j = n;
      if (n == 8) { if (v <= best[7].v) continue; j = 7; } else n++;
      for (; j > 0 && best[j - 1].v < v; j--) best[j] = best[j - 1];
      best[j].i = (int16_t)i; best[j].checked = false; best[j].v = v;
    }
    // Looking for land is the slow part, so only the leaders are checked: the first that stays in front wins.
    while (n) {
      int b = 0;
      for (int j = 1; j < n; j++) if (best[j].v > best[b].v) b = j;
      if (best[b].checked) { rec_ = best[b].i; break; }
      SpotView s;
      spotAt(best[b].i, s);
      best[b].checked = true;
      if (landOnWay(s.lat, s.lon) >= 0) best[b].v *= kRank.landFactor;
    }
  }
  recState_ = rec_ >= 0 ? RS_OK : unsafeKm < 1e9f ? RS_UNSAFE : old ? RS_OLD : RS_NONE;
}

// ---------------------------------------------------------------- on the map
void Plotter::drawStar(Canvas& c, float x, float y) const {
  static const int8_t k[] = { 0, -8, 2, -3, 8, -2, 3, 1, 5, 7, 0, 4, -5, 7, -3, 1, -8, -2, -2, -3 };
  c.disc(x, y, 9.5f, th().bar);
  c.shape(x, y, 0, k, 10, 1, th().spotSel);
}
// The recommended spot is outside the map: an arrow near the edge shows where.
void Plotter::drawRecPointer(Canvas& c) const {
  SpotView s;
  if (view_ != V_CHART || recState_ != RS_OK || onTrip() || !follow_ || !spotAt(rec_, s)) return;
  float x, y;
  project(s.lat, s.lon, x, y);
  if (x > chX_ + 4 && x < chX_ + chW_ - 4 && y > chY_ + 4 && y < chY_ + chH_ - 4) return;
  const float cx = chX_ + chW_ / 2.0f, cy = chY_ + chH_ / 2.0f, dx = x - cx, dy = y - cy;
  const float k = fminf(62 / fmaxf(1, fabsf(dx)), (chH_ / 2.0f - 28) / fmaxf(1, fabsf(dy)));  // clear of the buttons on the right
  static const int8_t a[] = { 0, -22, 8, -11, -8, -11 };
  c.shape(cx + dx * k, cy + dy * k, atan2f(dx, -dy) * 57.29578f, a, 3, 1, th().spotSel, th().bar, 1.6f);
  drawStar(c, cx + dx * k, cy + dy * k);
}

// ---------------------------------------------------------------- the card under the chart
int Plotter::cardTop() const {
  return view_ == V_CHART && !gMarineFeatures.mob().active && (onTrip() || set_.showPfz) ? CARD_Y : 286;
}
void Plotter::drawCard(Canvas& c) {
  if (cardTop() == 286 || !c.sees(CARD_Y, 286 - CARD_Y)) return;
  const Theme& t = th();
  const bool going = onTrip();
  c.rect(0, CARD_Y, SCR_W, 286 - CARD_Y, t.bg);
  c.rect(0, CARD_Y, SCR_W, 2, going ? t.route : t.ink);
  const int y1 = CARD_Y + 12, y2 = CARD_Y + 28, y3 = CARD_Y + 42;
  auto where = [&](const Place& p) {
    Line l;
    if (!gps_.valid) { l.add("--"); return l; }
    char b[16];
    fDist(b, sizeof b, distTo(p));
    l.add(b).fmt("  %03d\xC2\xB0", (int)lroundf(brgTo(p)) % 360);
    return l;
  };
  auto ok = [&](Color bg, Color f) { c.round(194, y2 - 9, 40, 18, 5, bg); c.text(214, y2, F15, f, "OK", AL_CENTER, 36); };

  if (going) {
    const Place p = tripPlace();
    static const int8_t k[] = { 0, 12, -8, 1, -8, -6, -5, -10, 5, -10, 8, -6, 8, 1 };
    c.shape(18, CARD_Y + 22, 0, k, 7, 1, t.route);
    c.text(36, y1, F15, t.ink, placeName(p), AL_LEFT, 150);
    c.text(36, y2, F18, t.ink, where(p), AL_LEFT, 152);
    c.text(234, y1, F15, t.ink, gps_.valid ? Line().fmt("%d%%", route_.progress()) : Line("--"), AL_RIGHT, 44);
    ok(t.sel, t.selInk);
    c.rect(8, y3 - 1, 224, 4, t.track);
    if (gps_.valid) c.rect(8, y3 - 1, 224 * route_.progress() / 100, 4, t.route);
    return;
  }
  SpotView s;
  if (recState_ == RS_OK && spotAt(rec_, s)) {
    Place p;
    p.lat = s.lat; p.lon = s.lon;
    drawSpotIcon(c, 17, CARD_Y + 22, s.level, false, 1);
    drawStar(c, 28, CARD_Y + 12);
    char id[16];
    spotId(s.lat, s.lon, id, sizeof id);
    Line l(s.cell ? T_BEST_NEAR : T_NEAR_ZONE);
    if (s.cell) l.add(": ").add(id);
    c.text(40, y1, F15, t.ink, l, AL_LEFT, s.cell ? 136 : 192);
    if (s.cell) c.text(234, y1, F18, t.ink, Line().fmt("%.1f%%", s.prob / 10.0f), AL_RIGHT, 54);
    c.text(40, y2, F18, t.ink, where(p), AL_LEFT, 148);
    ok(t.route, t.casing);
    const SpotSafety safe = spotSafety(s.lat, s.lon);
    Line a;
    if (s.cell) spotAge(a); else a.add(s.name);
    c.text(6, y3, F13, t.mute, a, AL_LEFT, 88);
    c.text(234, y3, F13, safe == SS_OK ? t.mute : t.ink, safetyText(safe), AL_RIGHT, 138);
    return;
  }
  Line a;
  switch (recState_) {
    case RS_NO_GPS: a.add(everFix_ ? T_GPS_LOST : T_GPS_SEARCH); break;
    case RS_OLD:    a.add(T_REC_OLD); break;
    case RS_UNSAFE: a = safetyText(recWhy_); break;
    case RS_EMPTY:  a.add(T_NO_SPOTS); break;
    default:        a.add(T_REC_NONE); break;
  }
  const bool warn = recState_ != RS_EMPTY && recState_ != RS_NONE;
  if (warn) c.rect(0, CARD_Y + 2, SCR_W, 20, t.warn);
  c.text(8, y1, F15, warn ? t.warnInk : t.ink, a, AL_LEFT, 224);
  c.text(8, y2, F13, t.ink, recState_ == RS_NO_GPS ? T_REC_NEEDS_GPS : T_REC_NO_PICK, AL_LEFT, 180);
  c.text(8, y3, F13, t.mute, Line("OK: ").add(T_EXPLORE), AL_LEFT, 180);
  ok(t.sel, t.selInk);
}

}  // namespace mui
