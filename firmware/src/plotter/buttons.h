#pragma once
// Four buttons -> key events. Pure logic: feed it raw levels and the time; no pins here.
//  short press   on release (so a two-button hold never also counts as two presses)
//  hold OK/Page  fires once at 800 ms
//  hold Up/Down  repeats every 160 ms after 450 ms (zooming, scrolling, moving the map)
//  Up + Down     held together 1.5 s = person overboard, from any screen
#include <stdint.h>
namespace mui {
enum Key : uint8_t { K_NONE, K_UP, K_DOWN, K_OK, K_PAGE, K_OK_HOLD, K_PAGE_HOLD, K_MOB };
enum BtnBit : uint8_t { B_UP = 1, B_DOWN = 2, B_OK = 4, B_PAGE = 8 };

class Buttons {
 public:
  static constexpr uint32_t DEBOUNCE = 30, HOLD = 800, REPEAT_AT = 450, REPEAT = 160, MOB_HOLD = 1500;
  // raw: BtnBit mask of the buttons that read pressed right now. At most one event per call.
  Key poll(uint8_t raw, uint32_t ms);
  uint8_t down() const { return down_; }
  uint8_t mobPct(uint32_t ms) const;  // 0..100 while Up and Down are both held

 private:
  struct B { bool raw, down, used; uint32_t edge, since, rep; } b_[4] = {};
  uint8_t down_ = 0;
  uint32_t both_ = 0;
  bool mobFired_ = false, combo_ = false;
};
}  // namespace mui
