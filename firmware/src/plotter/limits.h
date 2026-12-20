#pragma once
// Maritime boundaries and special zones: the stored data, and watching the boat against it.
// The data comes from tools/build_limits.py: a copy is built into the firmware, and a sync can replace it.
// Nothing here draws or knows about buttons, so the tests drive it directly.
#include <stdint.h>
#include <stddef.h>
#include "../config.h"
#include "chart_data.h"

namespace mui {

// Same order as KINDS in tools/build_limits.py.
enum LimitKind : uint8_t { LK_INTL, LK_EEZ, LK_CZ24, LK_TS12, LK_CORE, LK_SANCT, LK_BUFFER, LK_ESZ, LK_COUNT };
enum LimitRule : uint8_t { LR_NONE, LR_PERMIT, LR_NO_TRAWL, LR_COUNT };
constexpr int LIMITS_MAX = 24, LIMIT_PTS_MAX = 2000;
constexpr size_t LIMITS_MAX_BYTES = 20480;

struct LimitArea {
  uint8_t kind, rule, official, ring;  // official: corner points printed by a government. ring: the whole outline is border
  uint16_t first, n, real, pad;        // only the first `real` points are border; the rest closes the area far away or across land
  int32_t la0, la1, lo0, lo1;          // millionths of a degree
  uint32_t date;                       // of the source, UTC
  char name[32], src[40];
};
struct LimitHead {
  char magic[4];
  uint16_t version, size;
  uint32_t retrieved;                  // when the sources were read, UTC
  int32_t win[4], zones[4];            // where the national lines, and the zones, are known
  uint16_t areas, points;
};
struct LimitPt { int32_t la, lo; };

inline bool isZone(uint8_t kind) { return kind >= LK_CORE; }
inline bool isRouteLimit(uint8_t kind) { return kind <= LK_EEZ || isZone(kind); }  // 12 and 24 NM are shown, not warned about
float limitBuffer(uint8_t kind);  // metres before the border at which the warning starts; 0 = none

// Read-only data. load() checks everything before it lets go of the old copy.
class Limits {
 public:
  Limits();
  ~Limits();
  bool load(const uint8_t* p, size_t n);  // copied
  bool loadNewer(const uint8_t* p, size_t n);  // load(), but only when it was read from the sources later than what is here
  void useBuiltIn();
  void clear();  // no data at all: for the tests
  bool builtIn() const { return !own_; }
  bool has() const { return h_ != nullptr; }
  int count() const { return h_ ? h_->areas : 0; }
  const LimitArea& area(int i) const { return a_[i]; }
  const LimitPt* pts(int i) const { return p_ + a_[i].first; }
  uint32_t retrieved() const { return h_ ? h_->retrieved : 0; }
  bool old(uint32_t epoch) const { return epoch && h_ && epoch > h_->retrieved + (uint32_t)MATSYA_LIMIT_MAX_AGE_DAYS * 86400u; }
  bool covers(double lat, double lon) const { return inBox(h_ ? h_->win : nullptr, lat, lon); }
  bool coversZones(double lat, double lon) const { return inBox(h_ ? h_->zones : nullptr, lat, lon); }

  bool inside(int i, double lat, double lon) const;
  // For national lines "bad" is beyond the line, for zones it is inside.
  bool bad(int i, double lat, double lon) const { if (!isZone(area(i).kind) && !covers(lat, lon)) return false; const bool in = inside(i, lat, lon); return area(i).kind == LK_EEZ || area(i).kind == LK_CZ24 || area(i).kind == LK_TS12 ? !in : in; }
  float distance(int i, double lat, double lon) const;  // metres to the nearest border
  float crossing(int i, GeoPt a, GeoPt b) const;        // metres from a to the first border on the line a-b, or -1
  // The first border or zone a straight route meets (also when it starts inside), or -1.
  int onRoute(GeoPt a, GeoPt b, float& at) const;
  int zoneAt(double lat, double lon) const;             // strictest zone there, or -1

 private:
  static bool check(const uint8_t* p, size_t n);
  static bool inBox(const int32_t* b, double lat, double lon);
  void point(const uint8_t* p);
  uint8_t* own_ = nullptr;
  const LimitHead* h_ = nullptr;
  const LimitArea* a_ = nullptr;
  const LimitPt* p_ = nullptr;
};
extern Limits gLimits;

// A position good enough to decide on. Drift of a weak fix must not raise or clear a warning.
bool fixReliable(const GpsFix& g, float maxHdop);
inline float fixErrorM(const GpsFix& g) { return g.hdop * 5; }  // the NEO-6M is good to about 2.5 m x HDOP; twice that

enum LimitWhat : uint8_t { LW_ENTER, LW_LEAVE };
struct LimitEvent { uint32_t epoch; float lat, lon; uint8_t kind, what; char name[30]; };
constexpr int LIMIT_LOG = 8;
struct LimitLog { uint32_t n; LimitEvent e[LIMIT_LOG]; };  // newest first

class LimitWatch {
 public:
  struct State {
    int8_t side = -1;                // -1 not known yet, 0 the good side, 1 beyond the line or inside the zone
    uint8_t run = 0, nearRun = 0;    // fixes in a row that say otherwise
    bool near = false, nearSeen = false;
    bool seen = true;                // the skipper pressed OK for this entry
    bool left = false;               // gone out again before anybody pressed OK: the warning stays
    float dist = -1, ahead = -1;     // metres to the border; metres to it on the present course, -1 = not in the next minutes
  };
  void reset();
  // Call with every tick; only new fixes count. Returns true when something was crossed (see event()).
  bool update(const Limits& l, const GpsFix& g, float maxHdop, uint32_t epoch, uint32_t ms);
  const State& at(int i) const { return s_[i]; }
  const LimitEvent& event() const { return log_.e[0]; }
  LimitLog& log() { return log_; }
  const LimitLog& log() const { return log_; }

  int crossed(const Limits& l, bool zones) const;   // the area to warn about: unseen first, then the strictest; -1 none
  int approaching(const Limits& l, bool zones) const;
  int nearest(const Limits& l) const;               // closest border that warnings exist for
  bool unsure() const { return unsure_; }           // a border is close and the position is too poor to tell
  bool uncovered() const { return uncovered_; }     // the boat is where there is no data
  void see(int i, bool near);                       // the skipper pressed OK
 private:
  void note(const LimitArea& a, LimitWhat w, const GpsFix& g, uint32_t epoch);
  State s_[LIMITS_MAX];
  LimitLog log_ = {};
  uint32_t lastFix_ = 0, goodMs_ = 0;
  bool any_ = false, unsure_ = false, uncovered_ = false;
};

}  // namespace mui
