#include "buttons.h"
namespace mui {
constexpr uint32_t Buttons::DEBOUNCE, Buttons::HOLD, Buttons::REPEAT_AT, Buttons::REPEAT, Buttons::MOB_HOLD;
Key Buttons::poll(uint8_t raw, uint32_t ms) {
  static const Key kShort[4] = { K_UP, K_DOWN, K_OK, K_PAGE };
  Key out = K_NONE;
  for (int i = 0; i < 4; i++) {
    B& b = b_[i];
    const bool r = raw >> i & 1;
    if (r != b.raw) { b.raw = r; b.edge = ms; }
    if (ms - b.edge < DEBOUNCE || r == b.down) continue;
    if (!r && out != K_NONE) continue;  // one event per call: take this release next time
    b.down = r;
    if (r) { b.since = b.rep = ms; b.used = false; }
    else if (!b.used && !(combo_ && i < 2)) out = kShort[i];
  }
  down_ = (uint8_t)(b_[0].down | b_[1].down << 1 | b_[2].down << 2 | b_[3].down << 3);
  if (b_[0].down && b_[1].down) {
    if (!combo_) { combo_ = true; both_ = ms; mobFired_ = false; }
    if (!mobFired_ && ms - both_ >= MOB_HOLD) { mobFired_ = true; return K_MOB; }
    return out;
  }
  if (combo_) { if (!b_[0].down && !b_[1].down) combo_ = false; return out; }
  if (out != K_NONE) return out;
  for (int i = 0; i < 2; i++) {
    B& b = b_[i];
    if (b.down && ms - b.since >= REPEAT_AT && ms - b.rep >= REPEAT) { b.rep = ms; b.used = true; return kShort[i]; }
  }
  for (int i = 2; i < 4; i++) {
    B& b = b_[i];
    if (b.down && !b.used && ms - b.since >= HOLD) { b.used = true; return i == 2 ? K_OK_HOLD : K_PAGE_HOLD; }
  }
  return K_NONE;
}
uint8_t Buttons::mobPct(uint32_t ms) const {
  if (!combo_ || !b_[0].down || !b_[1].down) return 0;
  const uint32_t t = ms - both_;
  return t < 250 ? 0 : t >= MOB_HOLD ? 100 : (uint8_t)(t * 100 / MOB_HOLD);
}
}  // namespace mui
