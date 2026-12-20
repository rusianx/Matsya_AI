#pragma once
// Places and the active route: up to 8 points, steered one leg at a time.
#include <stdint.h>

namespace mui {

enum PlaceKind : uint8_t { PK_NONE, PK_HARBOUR, PK_MARK, PK_FISH, PK_MAP, PK_MOB, PK_ROUTE, PK_HOME };
struct Place {
  double lat, lon;
  uint8_t kind;
  int16_t ref;
  Place() : lat(0), lon(0), kind(PK_NONE), ref(0) {}
};

class Route {
 public:
  enum { MAX = 8 };
  static constexpr float ARRIVE_M = 120;  // for the points on the way. The last one is decided in expedition.h
  enum Event : uint8_t { NOTHING, LEG_DONE };

  bool active() const { return on_; }
  int count() const { return n_; }
  int leg() const { return leg_; }  // index of the point being steered to
  const Place& at(int i) const { return p_[i]; }
  const Place& target() const { return p_[leg_]; }
  void start(const Place& p, bool haveFrom, double lat, double lon);
  bool append(const Place& p);
  void stop() { on_ = false; n_ = 0; leg_ = 0; }
  void finish() { on_ = false; pct_ = 100; }  // arrived at the last point
  bool next(double lat, double lon);  // skip to the following point
  bool hasNext() const { return on_ && leg_ + 1 < n_; }
  Event update(double lat, double lon);  // call with every live fix

  // valid after update() with a live fix
  float legM() const { return legM_; }      // metres to the current point
  float bearing() const { return brg_; }
  float totalM() const { return totalM_; }  // metres to the end of the route
  float xte() const { return xte_; }        // metres off the line, + = boat is right of it
  int progress() const { return pct_; }     // 0..100
  bool hasFrom() const { return from_; }
  double fromLat() const { return fLat_; }
  double fromLon() const { return fLon_; }

 private:
  float rest(int i) const;
  Place p_[MAX];
  int8_t n_ = 0, leg_ = 0;
  bool on_ = false, from_ = false;
  double fLat_ = 0, fLon_ = 0;  // start of the current leg
  float legM_ = 0, brg_ = 0, totalM_ = 0, xte_ = 0, startM_ = 0;
  int8_t pct_ = 0;
};

}  // namespace mui
