#include "expedition.h"
#include <math.h>

namespace mui {

bool Arrival::update(const GpsFix& g, float m, float maxHdop) {
  if (g.valid && g.lastUpdateMs == last_) return false;  // the same position again
  last_ = g.lastUpdateMs;
  const bool in = g.valid && m < MATSYA_ARRIVE_M;
  const bool good = fixReliable(g, maxHdop) && fixErrorM(g) < MATSYA_ARRIVE_M / 2;
  weak_ = in && !good;
  run_ = in && good ? (uint8_t)(run_ + 1) : 0;
  if (run_ < MATSYA_ARRIVE_FIXES) return false;
  run_ = 0;
  return true;
}

void ClosingSpeed::update(const GpsFix& g, float brg) {
  if (!g.valid) { reset(); return; }
  if (g.lastUpdateMs == last_) return;
  last_ = g.lastUpdateMs;
  const float v = g.sogKnots * 0.51444f * cosf((g.cogDeg - brg) * 0.01745329f);
  if (n_ < 30) n_++;
  v_ += (v - v_) / n_;  // a plain average first, then the last half minute or so
}
uint32_t ClosingSpeed::eta(float m) const {
  if (n_ < 20 || v_ < 0.6f) return 0;
  const float s = m / v_;
  return s < 172800 ? (uint32_t)s + 1 : 0;
}

}  // namespace mui
