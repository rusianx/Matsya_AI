// The trip screen: the boat on the chart on its way to the spot, arriving, and going HOME. Also the HOME setting.
#include "ui.h"
#include <math.h>
#include "../nav_engine.h"

namespace mui {

constexpr uint32_t HAND_ZOOM_MS = 30000;  // after this the plotter frames boat and destination again

// ---------------------------------------------------------------- the boat on the screen
// Between two real positions the boat glides from the first to the second, so it is drawn up to a second late.
// It is never drawn ahead of the newest position, and stays there when GPS is lost.
void Plotter::onFix() {
  if (fixSeen_ && gps_.lastUpdateMs == fixSeen_) return;
  const bool first = !fixSeen_ || ms_ - fixMs_ > 3000;
  moveBoatFrom(first);
  fixGap_ = first ? 1 : (uint32_t)fminf(2000, fmaxf(200, (float)(ms_ - fixMs_)));
  fixSeen_ = gps_.lastUpdateMs; fixMs_ = ms_;
}
void Plotter::moveBoatFrom(bool jump) {
  if (jump || NavMath::haversineDistanceMeters(bLat_, bLon_, lat_, lon_) > 300) { bFromLat_ = lat_; bFromLon_ = lon_; }
  else { bFromLat_ = bLat_; bFromLon_ = bLon_; }
}
void Plotter::moveBoat() {
  const double t = fmin(1, (double)(ms_ - fixMs_) / fixGap_);
  bLat_ = bFromLat_ + (lat_ - bFromLat_) * t;
  bLon_ = bFromLon_ + (lon_ - bFromLon_) * t;
}

// ---------------------------------------------------------------- stages
void Plotter::updateTrip() {
  if (!onTrip()) return;
  if (!gps_.valid) closing_.reset();
  else if (route_.active()) closing_.update(gps_, route_.bearing());
  if (ex_.under() && route_.active() && !route_.hasNext() && arrival_.update(gps_, route_.legM(), set_.maxHdopWarn)) {
    route_.finish();
    ex_.stage = ex_.stage == EX_HOMEWARD ? EX_HOME : EX_REACHED;
    ex_.seen = false;
    arriveShow_ = true;
    saveState(true);
  }
  // Never over a question, an alarm or a person overboard: then it comes right after.
  if (arriveShow_ && view_ != V_ALERT && view_ != V_MOB && view_ != V_RESUME && view_ != V_CONFIRM && view_ != V_CHECK && !gMarineFeatures.mob().active) {
    arriveShow_ = false;
    if (view_ != V_EXP) open(V_EXP, true);
  }
}
void Plotter::endTrip() {
  route_.stop();
  ex_ = Expedition();
  arriveShow_ = frameSet_ = false;
  arrival_.reset(); closing_.reset();
}
Place Plotter::tripPlace() const {
  Place p = route_.active() ? route_.target() : ex_.dest;
  if (p.kind == PK_HOME && ex_.stage == EX_GOING) p.kind = PK_MAP;  // HOME was moved on the way back
  return p;
}
bool Plotter::isHome(const Place& p) const {
  if (p.kind == PK_HOME) return true;
  if (ex_.fromHome && NavMath::haversineDistanceMeters(p.lat, p.lon, ex_.homeAt.lat, ex_.homeAt.lon) < 5) return true;
  return hasHome() && NavMath::haversineDistanceMeters(p.lat, p.lon, home().lat, home().lon) < 5;
}
// HOME is only ever a place the skipper chose. Without one, this opens the page to choose it.
void Plotter::goHome() {
  if (!ex_.fromHome && !hasHome()) { open(V_HOME); return; }
  pick_ = ex_.fromHome ? ex_.homeAt : home();
  open(V_CHECK);
}

// ---------------------------------------------------------------- the map
int Plotter::expTop() const { return top() + (ex_.there() && !ex_.seen ? 56 : 24); }

// Boat and destination both stay on screen. The map stands still until one of them would leave it, or both
// fit in one zoom step closer, so the boat is seen moving over the chart.
void Plotter::expFrame(int y0, int y1) {
  const Place d = tripPlace();
  const float w = SCR_W / 2.0f - 22, h = (y1 - y0) / 2.0f - 26;
  if (zoomMs_ && ms_ - zoomMs_ > HAND_ZOOM_MS) { zoomMs_ = 0; frameSet_ = false; }
  if (!havePos_) { frLat_ = d.lat; frLon_ = d.lon; if (!zoomMs_) frZoom_ = 5; }
  else if (zoomMs_) { frLat_ = bLat_; frLon_ = bLon_; }  // zoomed by hand: the boat in the middle
  else {
    const float dx = (float)fabs(d.lon - bLon_) * 105.6f / 2, dy = (float)fabs(d.lat - bLat_) * 110.57f / 2;
    int z = 1;
    while (z < ZOOMS - 1 && (dx * kZoom[z] > w || dy * kZoom[z] > h)) z++;
    auto out = [&](double la, double lo) { return fabs(lo - frLon_) * 105.6 * kZoom[frZoom_] > w + 8 || fabs(la - frLat_) * 110.57 * kZoom[frZoom_] > h + 8; };
    const bool closer = z < frZoom_ && dx * kZoom[z] < w * 0.85f && dy * kZoom[z] < h * 0.85f;
    if (!frameSet_ || closer || out(bLat_, bLon_) || out(d.lat, d.lon)) {
      const bool both = dx * kZoom[z] <= w && dy * kZoom[z] <= h;
      frZoom_ = (uint8_t)z;
      frLat_ = both ? (bLat_ + d.lat) / 2 : bLat_;
      frLon_ = both ? (bLon_ + d.lon) / 2 : bLon_;
      frameSet_ = both;
    }
  }
  chartSetup(0, y0, SCR_W, y1 - y0, frLat_, frLon_, kZoom[frZoom_]);
}

void Plotter::drawExp(Canvas& c) {
  const Theme& t = th();
  const Place d = tripPlace();
  const bool live = gps_.valid, there = ex_.there(), back = ex_.stage == EX_HOMEWARD || ex_.stage == EX_HOME;
  drawMap(c);

  // what is going on, in words
  const int y = top(), hh = expTop() - y;
  const bool news = there && !ex_.seen;
  const Color bg = news ? t.ok : back ? t.route : t.bar, f = news ? t.okInk : back ? t.casing : t.barInk;
  c.rect(0, y, SCR_W, hh, bg);
  Line n = placeName(d);
  if (back && d.kind == PK_HOME) n = Line();
  if (news) {
    c.text(120, y + 17, F24, f, back ? T_X_HOME_REACHED : T_X_REACHED, AL_CENTER, 232);
    c.text(120, y + 42, F18, f, n.empty() ? Line(T_X_HOME) : n, AL_CENTER, 232);
  } else {
    Line l;
    if (ex_.stage == EX_HOMEWARD) { l.add(T_X_RETURNING); if (!n.empty()) l.add(": ").add(n); }
    else l.add(there ? T_X_AT : T_X_TO).add(": ").add(n.empty() ? Line(T_X_HOME) : n);
    c.text(120, y + 12, F18, f, l, AL_CENTER, 232);
  }

  // numbers: only from a live position
  if (!c.sees(EXP_Y, 286 - EXP_Y)) return;
  c.rect(0, EXP_Y, SCR_W, 286 - EXP_Y, t.bg);
  c.rect(0, EXP_Y, SCR_W, 2, back ? t.route : t.ink);
  Line v[4];
  for (Line& l : v) l.add("--");
  if (live) {
    char b[16];
    fDist(b, sizeof b, route_.active() ? route_.totalM() : distTo(d));
    v[0] = Line(b);
    if (distTo(d) > 25) v[1] = Line().fmt("%03d\xC2\xB0", (int)lroundf(brgTo(d)) % 360);  // on top of it every direction is right
    v[2] = Line().fmt("%.1f", uSpeed(gps_.sogKnots));
    const uint32_t s = route_.active() ? closing_.eta(route_.totalM()) : 0;
    if (s && epoch_) { fClock(b, sizeof b, epoch_ + s); v[3] = Line(b); }
  }
  const int ly = EXP_Y + 14;
  value(c, 41, ly, 80, v[0], T_TO_GO, F24);
  value(c, 104, ly, 48, v[1], T_BEARING, F24);
  value(c, 157, ly, 58, v[2], Line(T_SOG).fmt(" %s", nSpeed()), F24);
  value(c, 213, ly, 52, v[3], T_ETA, F24);

  const int by = EXP_Y + 54;
  c.rect(0, by - 9, SCR_W, 1, t.line);
  Line g;
  bool weak = true;
  if (!live) {
    g.add(everFix_ ? T_GPS_LOST : T_GPS_SEARCH);
    if (everFix_) g.fmt(" %u s", (unsigned)((ms_ - lostMs_) / 1000));
  } else {
    weak = !fixReliable(gps_, set_.maxHdopWarn);
    g.add(weak ? T_X_GPS_WEAK : T_X_GPS_GOOD);
    if (weak) g.fmt(" (%d)", gps_.satellites);
  }
  const int gw = g.width(F13) < 92 ? g.width(F13) : 92, bx = gw + 13;  // the name of a zone gets the rest
  if (weak) c.rect(0, by - 8, gw + 10, 17, t.warn);
  c.text(5, by, F13, weak ? t.warnInk : t.mute, g, AL_LEFT, 92);

  Line b;
  bool warn = true;
  const int i = watch_.nearest(gLimits);
  if (arrival_.weak()) b.add(T_X_UNSURE_ARR);
  else if (watch_.unsure()) b.add(T_B_UNSURE_S);
  else if (!gLimits.has() || watch_.uncovered()) b.add(T_B_NO_DATA);
  else {
    warn = false;
    const int in = watch_.crossed(gLimits, false) >= 0 ? watch_.crossed(gLimits, false) : watch_.crossed(gLimits, true);
    if (in >= 0) { warn = true; b = limitState(in); b.add(": ").add(gLimits.area(in).name); if (b.width(F13) > 230 - bx) b = Line(gLimits.area(in).name); }
    else if (live && i >= 0 && watch_.at(i).dist < 30000) {
      char q[16];
      fDist(q, sizeof q, watch_.at(i).dist);
      warn = watch_.at(i).near;
      b.add(gLimits.area(i).name).add(" ").add(q);
    } else b.add(live ? T_B_NONE_NEAR : T_NOT_CHECKED);
  }
  if (warn) c.rect(bx - 1, by - 8, SCR_W + 1 - bx, 17, t.warn);
  c.text(235, by, F13, warn ? t.warnInk : t.mute, b, AL_RIGHT, 232 - bx);
}

// ---------------------------------------------------------------- its buttons
void Plotter::expKey(Key k) {
  if (k == K_UP || k == K_DOWN) {
    if (k == K_UP && frZoom_ > 0) frZoom_--;
    if (k == K_DOWN && frZoom_ < ZOOMS - 1) frZoom_++;
    zoomMs_ = ms_ ? ms_ : 1;
    return;
  }
  const bool news = ex_.there() && !ex_.seen;
  if (k == K_OK) {
    ex_.seen = true;
    if (ex_.stage == EX_HOME) { endTrip(); saveState(true); open(V_CHART, true); }
    else if (ex_.stage == EX_HOMEWARD) open(V_STEER, true);
    else goHome();
  } else if (k == K_PAGE) {
    if (!news) { open(V_EXP_MENU); return; }
    ex_.seen = true;
    saveState(true);
    if (ex_.stage == EX_REACHED) toast(T_X_STAYING, 1);
  }
}
int Plotter::expCmds(uint8_t* o) const {
  int n = 0;
  if (route_.active()) o[n++] = EM_STEER;
  if (ex_.stage == EX_GOING || ex_.stage == EX_REACHED) o[n++] = EM_HOME;
  if (route_.hasNext()) o[n++] = EM_NEXT;
  o[n++] = EM_CHART;
  if (ex_.dest.kind == PK_FISH && spotFind((float)ex_.dest.lat, (float)ex_.dest.lon) >= 0) o[n++] = EM_DETAIL;
  o[n++] = EM_BORDERS;
  o[n++] = EM_SET_HOME;
  o[n++] = EM_STOP;
  return n;
}
void Plotter::rowExp(int i, Row& r) {
  uint8_t o[10];
  expCmds(o);
  switch (o[i]) {
    case EM_STEER: r.a.add(T_STEER); break;
    case EM_CHART: r.a.add(T_X_CHART); break;
    case EM_NEXT: r.a.add(T_NEXT_PT); break;
    case EM_DETAIL: r.a.add(T_DETAILS); break;
    case EM_BORDERS: r.a.add(T_B_TITLE); r.more = true; break;
    case EM_HOME: r.a.add(T_GO_HOME); break;
    case EM_SET_HOME: r.a.add(T_X_HOME); r.b = homeName(); r.more = true; break;
    default: r.a.add(T_X_STOP); break;
  }
}
void Plotter::runTrip(uint8_t cmd) {
  switch (cmd) {
    case EM_STEER: open(V_STEER, true); break;
    case EM_CHART: open(V_CHART, true); follow_ = true; break;
    case EM_NEXT:
      route_.next(lat_, lon_);
      if (gps_.valid) route_.update(lat_, lon_);
      frameSet_ = false;
      saveState(true);
      back();
      break;
    case EM_DETAIL: openSpot(spotFind((float)ex_.dest.lat, (float)ex_.dest.lon)); break;
    case EM_BORDERS: open(V_BORDERS); break;
    case EM_HOME: goHome(); break;
    case EM_SET_HOME: open(V_HOME); break;
    case EM_STOP: confirm_ = CF_STOP; open(V_CONFIRM); break;
  }
}

// ---------------------------------------------------------------- HOME
Line Plotter::homeName() const {
  if (!hasHome()) return Line(T_X_NOT_SET);
  if (set_.homeKind == 1) return Line(kHarbourName[set_.homeIdx]);
  return Line().fmt("%.3f, %.3f", set_.homeLat, set_.homeLon);
}
// My position, where the trip began (when known), then the harbours.
void Plotter::rowHome(int i, Row& r) {
  const int own = ex_.hasStart ? 2 : 1;
  if (i == 0) { r.a.add(T_X_HOME_HERE); if (!gps_.valid) r.sub.add(T_NEED_GPS); return; }
  if (i < own) { r.a.add(T_X_HOME_START); return; }
  r.a.add(kHarbourName[i - own]);
  if (set_.homeKind == 1 && set_.homeIdx == i - own) r.b.add(T_X_HOME);
}
void Plotter::homeKey(Key k) {
  const int own = ex_.hasStart ? 2 : 1, n = own + LANDING_CENTRE_COUNT, step = k == K_UP ? -1 : k == K_DOWN ? 1 : 0;
  int16_t& cur = cur_[V_HOME];
  cur = (int16_t)((cur + step + n) % n);
  if (k != K_OK) return;
  if (cur == 0 && !fixReliable(gps_, set_.maxHdopWarn)) { toast(T_NEED_GPS, 2); return; }  // a poor position would be a wrong home for good
  if (cur < own) {
    set_.homeKind = 2;
    set_.homeLat = cur ? ex_.startLat : lat_; set_.homeLon = cur ? ex_.startLon : lon_;
  } else { set_.homeKind = 1; set_.homeIdx = (uint8_t)(cur - own); }
  ex_.fromHome = false;  // chosen again on the way: this is the one to go back to, not the HOME it left from
  if (ex_.stage == EX_HOMEWARD && NavMath::haversineDistanceMeters(ex_.dest.lat, ex_.dest.lon, home().lat, home().lon) > 5) ex_.stage = EX_GOING;
  changed();
  back();
  toast(T_X_HOME_SAVED, 1);
}
void Plotter::drawHome(Canvas& c) {
  const Theme& t = th();
  const int y = top();
  if (!hasHome()) c.rect(0, y, SCR_W, 26, t.warn);
  c.text(12, y + 14, F18, hasHome() ? t.ink : t.warnInk, hasHome() ? Line(T_X_HOME_NOW).add(": ").add(homeName()) : Line(T_X_HOME_NONE), AL_LEFT, 216);
  c.text(12, y + 36, F15, t.mute, T_X_HOME_WHY, AL_LEFT, 216);
  list(c, y + 48, (ex_.hasStart ? 2 : 1) + LANDING_CENTRE_COUNT, cur_[V_HOME], 31, &Plotter::rowHome);
}

}  // namespace mui
