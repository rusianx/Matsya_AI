#pragma once
// A trip to a fishing spot and back: which stage it is in, and deciding that the boat has arrived.
//
//   IDLE -> GOING -> REACHED -> HOMEWARD -> HOME_REACHED      HOMEWARD can start from any stage, always after a question;
//                                                             a new destination starts GOING again; stop() ends it.
//
// Arrival: MATSYA_ARRIVE_FIXES good positions in a row, each within MATSYA_ARRIVE_M of the place. A fix is good when
// limits.h calls it reliable and its likely error is under half that distance. One jump into the circle is not arrival.
#include "limits.h"
#include "route.h"

namespace mui {

enum TripStage : uint8_t { EX_IDLE, EX_GOING, EX_REACHED, EX_HOMEWARD, EX_HOME, EX_STAGES };

class Arrival {
 public:
  void reset() { run_ = 0; weak_ = false; }
  // True once, on the fix that settles it.
  bool update(const GpsFix& g, float metres, float maxHdop);
  bool weak() const { return weak_; }  // inside the circle, but the position is too poor to say so
 private:
  uint8_t run_ = 0;
  bool weak_ = false;
  uint32_t last_ = 0;
};

// Speed towards the destination, averaged, for an arrival time that means something.
class ClosingSpeed {
 public:
  void reset() { n_ = 0; v_ = 0; last_ = 0; }
  void update(const GpsFix& g, float bearing);
  // Seconds to go, or 0 when the boat is too slow, turned away or not followed long enough.
  uint32_t eta(float metres) const;
 private:
  float v_ = 0;  // m/s
  uint16_t n_ = 0;
  uint32_t last_ = 0;
};

struct Expedition {
  uint8_t stage;
  bool seen;            // the arrival message was answered
  bool fromHome;        // it started at HOME, and goes back to that HOME, unless the skipper picks another one on the way
  bool hasStart;
  Place dest, homeAt;   // where it goes or went; the HOME of this trip
  double startLat, startLon;  // where the boat was when it began
  Expedition() : stage(EX_IDLE), seen(true), fromHome(false), hasStart(false), startLat(0), startLon(0) {}
  bool under() const { return stage == EX_GOING || stage == EX_HOMEWARD; }
  bool there() const { return stage == EX_REACHED || stage == EX_HOME; }
};

}  // namespace mui
