#include "route.h"
#include <math.h>
#include "../nav_engine.h"

namespace mui {

constexpr float Route::ARRIVE_M;

static float dist(double a, double b, double c, double d) { return (float)NavMath::haversineDistanceMeters(a, b, c, d); }

float Route::rest(int i) const {
  float m = 0;
  for (int k = i; k + 1 < n_; k++) m += dist(p_[k].lat, p_[k].lon, p_[k + 1].lat, p_[k + 1].lon);
  return m;
}
void Route::start(const Place& p, bool haveFrom, double lat, double lon) {
  p_[0] = p;
  n_ = 1; leg_ = 0; on_ = true;
  from_ = haveFrom; fLat_ = lat; fLon_ = lon;
  startM_ = 0; pct_ = 0; xte_ = 0;
}
bool Route::append(const Place& p) {
  if (n_ >= MAX) return false;
  p_[n_++] = p;
  startM_ = 0;  // progress is measured again for the longer route
  return true;
}
bool Route::next(double lat, double lon) {
  if (!hasNext()) return false;
  leg_++;
  from_ = true; fLat_ = lat; fLon_ = lon;
  return true;
}
Route::Event Route::update(double lat, double lon) {
  if (!on_) return NOTHING;
  if (!from_) { from_ = true; fLat_ = lat; fLon_ = lon; }
  const Place& t = p_[leg_];
  legM_ = dist(lat, lon, t.lat, t.lon);
  brg_ = NavMath::computeTrueBearingDeg(lat, lon, t.lat, t.lon);
  totalM_ = legM_ + rest(leg_);
  if (totalM_ > startM_) startM_ = totalM_;
  pct_ = startM_ > 1 ? (int8_t)(100 - totalM_ * 100 / startM_) : 0;

  const double R = 6371000.0, K = 0.017453292519943295;
  const double d13 = dist(fLat_, fLon_, lat, lon) / R;
  const double turn = (NavMath::computeTrueBearingDeg(fLat_, fLon_, lat, lon) - NavMath::computeTrueBearingDeg(fLat_, fLon_, t.lat, t.lon)) * K;
  xte_ = (float)(asin(sin(d13) * sin(turn)) * R);
  const float legLen = dist(fLat_, fLon_, t.lat, t.lon), along = (float)(d13 * R * cos(turn));
  // close enough, or already past the point and not far to the side
  if (hasNext() && (legM_ < ARRIVE_M || (legLen > 500 && along > legLen && legM_ < 400))) { next(lat, lon); return LEG_DONE; }
  return NOTHING;
}

}  // namespace mui
