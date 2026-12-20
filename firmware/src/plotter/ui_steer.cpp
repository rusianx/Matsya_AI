// Steering and person-overboard screens.
#include "ui.h"
#include <math.h>
#include "../nav_engine.h"

namespace mui {

void Plotter::drawSteer(Canvas& c) {
  const Theme& t = th();
  const int y0 = top(), H = 286 - y0;
  Place to;
  const bool go = target(to), live = gps_.valid;
  float hd = 0;
  bool fromGps = false;
  const bool hok = headingOk(hd, fromGps);
  const int r = H > 250 ? 60 : 50, cy = y0 + 46 + r;

  if (!go) {
    dial(c, 120, cy - 14, r, hd, 0, t.sel, false);
    c.text(120, cy - 14, F34, t.ink, hok ? Line().fmt("%03d\xC2\xB0", (int)lroundf(hd) % 360) : Line("--"), AL_CENTER);
    const bool mob = gMarineFeatures.mob().active;  // active, but no position could be saved
    c.text(120, cy + r + 14, F24, t.ink, mob ? T_MOB_NOPOS : T_NO_DEST, AL_CENTER, 226);
    if (!mob) c.text(120, cy + r + 36, F15, t.mute, T_NO_DEST_HELP, AL_CENTER, 226);
    const int y = 252;
    c.rect(12, y - 12, 216, 1, t.line);
    value(c, 60, y + 4, 116, live ? Line().fmt("%.1f %s", uSpeed(gps_.sogKnots), nSpeed()) : Line("--"), T_SOG, F18);
    value(c, 180, y + 4, 116, live && gps_.sogKnots >= 0.5f ? Line().fmt("%03d\xC2\xB0", (int)lroundf(gps_.cogDeg) % 360) : Line("--"), T_COG, F18);
    return;
  }

  const float brg = brgTo(to), rel = NavMath::wrap180(brg - hd);
  const bool can = live && hok, straight = can && fabsf(rel) <= 8;
  const Color bg = !can ? t.warn : straight ? t.ok : t.bg, f = !can ? t.warnInk : straight ? t.okInk : t.ink;
  c.rect(0, y0, SCR_W, 30, bg);
  Line msg;
  if (!live) msg.add(everFix_ ? T_GPS_LOST : T_GPS_SEARCH);
  else if (!hok) msg.add(T_NO_DIR);
  else if (straight) msg.add(T_STRAIGHT);
  else if (fabsf(rel) > 150) msg.add(T_TURN_BACK);
  else msg.add(rel > 0 ? T_TURN_R : T_TURN_L).fmt(" %d\xC2\xB0", (int)lroundf(fabsf(rel)));
  c.text(120, y0 + 15, F24, f, msg, AL_CENTER, 232);

  if (!live) {  // never steer by an old position
    c.wrap(16, y0 + 50, 208, F24, t.ink, T_HOLD_HDG, AL_CENTER, 27, 2);
    c.text(120, y0 + 112, F34, t.ink, hok ? Line().fmt("%03d\xC2\xB0", (int)lroundf(hd) % 360) : Line("--"), AL_CENTER);
    c.text(120, y0 + 136, F13, t.mute, T_HDG, AL_CENTER);
  } else if (!hok) {
    c.wrap(16, cy - 20, 208, F24, t.ink, T_NO_DIR_HELP, AL_CENTER, 28, 3);
  } else {
    dial(c, 120, cy, r, hd, brg, to.kind == PK_MOB ? t.danger : straight ? t.gWind : t.sel, true);
    c.text(10, y0 + 42, F13, t.mute, fromGps ? T_COG : T_HDG);
    c.text(10, y0 + 64, F24, t.ink, Line().fmt("%03d\xC2\xB0", (int)lroundf(hd) % 360), AL_LEFT, 46);
    c.text(230, y0 + 42, F13, t.mute, T_BEARING, AL_RIGHT, 56);
    c.text(230, y0 + 64, F24, t.ink, Line().fmt("%03d\xC2\xB0", (int)lroundf(brg) % 360), AL_RIGHT, 46);
  }

  // numbers
  const bool mob = to.kind == PK_MOB;
  const float m = live ? (mob ? distTo(to) : route_.totalM()) : 0, kt = gps_.sogKnots;
  char b[16];
  Line dist("--"), eta("--"), left("--"), xt("--");
  if (live) { fDist(b, sizeof b, m); dist = Line(b); }
  if (live && kt >= 0.8f) {
    const uint32_t s = (uint32_t)(m / (kt * 0.51444f));
    if (s < 360000) {
      fDur(b, sizeof b, s); left = Line(b);
      if (epoch_) { fClock(b, sizeof b, epoch_ + s); eta = Line(b); }
    }
  }
  if (live && !mob && route_.hasFrom()) {
    const float x = route_.xte();
    fDist(b, sizeof b, fabsf(x));
    xt = Line(b);
    if (fabsf(x) >= 10) xt.add(x > 0 ? " >" : " <");  // which side the boat is on
  }
  const int yb = cy + r + (H > 250 ? 12 : 8);
  c.rect(8, yb, 224, 1, t.line);
  const int y1 = yb + 12, y2 = y1 + 36;
  value(c, 42, y1, 78, dist, T_TO_GO, F18);
  value(c, 120, y1, 76, live ? Line().fmt("%.1f %s", uSpeed(kt), nSpeed()) : Line("--"), T_SOG, F18);
  value(c, 198, y1, 78, eta, T_ETA, F18);
  if (mob) return;
  value(c, 42, y2, 78, xt, T_XTE, F18);
  value(c, 120, y2, 76, live && kt >= 0.5f ? Line().fmt("%03d\xC2\xB0", (int)lroundf(gps_.cogDeg) % 360) : Line("--"), T_COG, F18);
  value(c, 198, y2, 78, left, T_TIME_LEFT, F18);
  const int pw = 224 * route_.progress() / 100;
  c.rect(8, 280, 224, 4, t.track);
  if (live) c.rect(8, 280, pw, 4, t.route);
}

void Plotter::drawMob(Canvas& c) {
  const Theme& t = th();
  const MobState& m = gMarineFeatures.mob();
  const Color f = t.critInk;
  c.rect(0, 20, SCR_W, 266, t.crit);
  c.text(120, 38, F24, f, T_MOB, AL_CENTER, 232);
  Place p;
  const bool known = target(p), live = gps_.valid;
  float hd;
  bool g;
  if (!known) c.wrap(14, 92, 212, F24, f, T_MOB_NOPOS, AL_CENTER, 30, 3);
  else {
    const float brg = brgTo(p);
    const bool hok = headingOk(hd, g);
    c.ring(120, 126, 67, 70, f);
    if (live && hok) arrow(c, 120, 126, brg - hd, 1.22f, f);
    else if (!live) c.wrap(62, 116, 116, F18, f, everFix_ ? T_GPS_LOST : T_GPS_SEARCH, AL_CENTER, 22, 3);
    else c.wrap(62, 106, 116, F18, f, T_NO_DIR, AL_CENTER, 22, 3);
    char b[16] = "--";
    if (live) fDist(b, sizeof b, distTo(p));
    c.text(78, 222, F34, f, b, AL_CENTER, 140);
    c.text(192, 222, F34, f, live ? Line().fmt("%03d\xC2\xB0", (int)lroundf(brg) % 360) : Line("--"), AL_CENTER, 84);
  }
  if (known && m.posWasOld) c.text(120, 248, F15, f, T_MOB_AGE, AL_CENTER, 230);
  else if (m.markedAtMs) {
    Line l;
    ageText(l, (ms_ - m.markedAtMs) / 1000);
    c.text(120, 248, F15, f, l, AL_CENTER, 230);
  }
  c.text(120, 272, F18, f, T_HOLD_OK_CLEAR, AL_CENTER, 230);
}

}  // namespace mui
