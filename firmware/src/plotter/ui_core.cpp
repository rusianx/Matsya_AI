#include "ui.h"
#include <math.h>
#include <string.h>
#include <new>
#include "../nav_engine.h"

namespace mui {

extern const float kZoom[ZOOMS] = { 200, 100, 50, 25, 12, 6, 3, 1.5f, 0.8f, 0.41f };
// same order as kLandingCentres
extern const Tx kHarbourName[LANDING_CENTRE_COUNT] = { T_H_ALIBAG, T_H_MURUD, T_H_SASSOON, T_H_VERSOVA, T_H_UTTAN, T_H_ARNALA,
                                                       T_H_SATPATI, T_H_HARNAI, T_H_MIRKARWADA, T_H_MALVAN, T_H_VENGURLA };

// ---------------------------------------------------------------- saved state (power-cut recovery)
struct SaveBlob {
  uint32_t magic, epoch;
  TripStats trip;
  Route route;
  double lat, lon;
  Expedition ex;
  uint32_t crc;
};
struct LimitBlob { uint32_t magic; LimitLog log; uint32_t crc; };
struct HistBlob { uint32_t magic, n; TripRecord r[HIST_MAX]; uint32_t crc; };
struct TrackBlob { uint32_t magic, n; TrackPoint p[MAX_TRACK_POINTS]; uint32_t crc; };
struct ChoiceBlob { uint32_t magic; float lat, lon; uint32_t crc; };
constexpr uint32_t SAVE_MAGIC = 0x3153544Du;

// One shared buffer: only one blob is read or written at a time.
static union Scratch { uint8_t raw[1]; TrackBlob track; uint64_t align; Scratch() {} } sBuf;

template <class T> static bool readBlob(Host* h, const char* name, T& b) {
  return h->read(name, &b, sizeof b) && b.magic == SAVE_MAGIC && b.crc == crc32(&b, (const uint8_t*)&b.crc - (const uint8_t*)&b);
}
template <class T> static bool writeBlob(Host* h, const char* name, T& b) {
  b.magic = SAVE_MAGIC;
  b.crc = crc32(&b, (const uint8_t*)&b.crc - (const uint8_t*)&b);
  return h->write(name, &b, sizeof b);
}
static SaveBlob& saveBuf() { static_assert(sizeof(SaveBlob) <= sizeof(TrackBlob), "scratch"); return *reinterpret_cast<SaveBlob*>(sBuf.raw); }
static HistBlob& histBuf() { static_assert(sizeof(HistBlob) <= sizeof(TrackBlob), "scratch"); return *reinterpret_cast<HistBlob*>(sBuf.raw); }

// The marine package: cells, zones, named places, conditions and their origin in one file, "marine".
// Only the latest is kept. It is written once per sync, and the old one stays until the new one is verified.
bool Plotter::saveSpots() {
  SpotBlob* b = new (std::nothrow) SpotBlob;  // 8 KB, only needed for a moment
  if (!b) return false;
  spotsToBlob(*b);
  const bool ok = writeBlob(host_, "marine", *b);
  delete b;
  return ok;
}
void Plotter::saveSpotChoice() {
  ChoiceBlob b = {};
  if (readBlob(host_, "choice", b) && b.lat == selLat_ && b.lon == selLon_) return;  // spare the flash
  b.lat = selLat_; b.lon = selLon_;
  writeBlob(host_, "choice", b);
}
void Plotter::saveLimitLog() {
  LimitBlob b = {};
  b.log = watch_.log();
  writeBlob(host_, "limlog", b);
}
void Plotter::loadLimitLog() {
  LimitBlob b = {};
  if (readBlob(host_, "limlog", b) && b.log.n <= (uint32_t)LIMIT_LOG) watch_.log() = b.log;
}
void Plotter::loadSpots() {
  SpotBlob* b = new (std::nothrow) SpotBlob;
  if (b && readBlob(host_, "marine", *b)) spotsFromBlob(*b);
  delete b;
  ChoiceBlob k = {};
  if (readBlob(host_, "choice", k) && spotFind(k.lat, k.lon) >= 0) { sel_ = true; selLat_ = k.lat; selLon_ = k.lon; }
  spotsChanged(false);
}

void Plotter::begin(Host* host, const MarineSettings& s, uint32_t ms) {
  host_ = host;
  set_ = s;
  ms_ = spdMs_ = cmpOkMs_ = lastSave_ = lastTrackSave_ = ms;
  memset(spdHist_, 255, sizeof spdHist_);
  memset(hist_, 0, sizeof hist_);
  memset(&savedTrip_, 0, sizeof savedTrip_);
  if (set_.homeIdx >= LANDING_CENTRE_COUNT) set_.homeIdx = 0;
  applySettings();
  lat_ = kLandingCentres[0].lat; lon_ = kLandingCentres[0].lon;  // where the chart opens until GPS is found; no boat is drawn there
  if (hasHome()) { lat_ = home().lat; lon_ = home().lon; }
  HistBlob& hb = histBuf();
  if (readBlob(host_, "trips", hb) && hb.n <= (uint32_t)HIST_MAX) { histN_ = (uint8_t)hb.n; memcpy(hist_, hb.r, sizeof hist_); }
  loadSpots();
  loadLimitLog();
  loadState();
  bLat_ = bFromLat_ = lat_; bLon_ = bFromLon_ = lon_;
  if (resume_) { open(V_RESUME); gMarineFeatures.pauseTrip(true); }
  if (gMarineFeatures.mob().active) open(V_MOB);
}
void Plotter::loadState() {
  SaveBlob& b = saveBuf();
  if (!readBlob(host_, "state", b)) return;
  if (b.lat != 0) { lat_ = b.lat; lon_ = b.lon; havePos_ = true; }
  savedTrip_ = b.trip;
  savedRoute_ = b.route;
  savedEx_ = b.ex;
  if (savedEx_.stage >= EX_STAGES) savedEx_ = Expedition();
  resume_ = b.trip.distanceMeters > 100 || b.route.active() || savedEx_.stage != EX_IDLE;
}
void Plotter::saveState(bool force) {
  if (resume_ || (!force && (!everFix_ || ms_ - lastSave_ < 60000))) return;
  lastSave_ = ms_;
  SaveBlob& b = saveBuf();
  memset((void*)&b, 0, sizeof b);
  b.epoch = epoch_;
  b.trip = gMarineFeatures.trip();
  b.route = route_;
  b.ex = ex_;
  if (havePos_) { b.lat = lat_; b.lon = lon_; }
  writeBlob(host_, "state", b);
  if (force || ms_ - lastTrackSave_ > 180000) {
    lastTrackSave_ = ms_;
    TrackBlob& t = sBuf.track;
    memset((void*)&t, 0, sizeof t);
    t.n = (uint32_t)gMarineFeatures.trackCount();
    for (uint32_t i = 0; i < t.n; i++) t.p[i] = *gMarineFeatures.trackAt(i);
    writeBlob(host_, "track", t);
  }
}
void Plotter::finishTrip() {
  const TripStats& t = resume_ ? savedTrip_ : gMarineFeatures.trip();
  if (t.distanceMeters > 100) {
    if (histN_ == HIST_MAX) histN_--;
    memmove(hist_ + 1, hist_, histN_ * sizeof hist_[0]);
    const TripRecord r = { t.startEpoch, t.totalSec, t.movingSec, (float)t.distanceMeters, t.maxSogKnots };
    hist_[0] = r;
    histN_++;
    HistBlob& b = histBuf();
    memset(&b, 0, sizeof b);
    b.n = histN_;
    memcpy(b.r, hist_, sizeof hist_);
    writeBlob(host_, "trips", b);
  }
  resume_ = false;
  endTrip();
  gMarineFeatures.clearTrackAndTrip(false);
  saveState(true);
}
void Plotter::applySettings() {
  recDue_ = true;
  setMarathi(set_.marathi);
  gUnits.tempF = set_.tempF;
  gUnits.kmh = set_.speedKmh;
  gUnits.nm = set_.unitsNm;
  gUnits.mbar = set_.pressMbar;
  gUnits.depth = set_.depthUnit;
}

// ---------------------------------------------------------------- time, position, alerts
void Plotter::setClock(uint32_t e) {
  if (e < 1700000000u) return;
  epoch_ = e;
  epochMs_ = ms_;
}
void Plotter::weatherChanged() { gWx.setPlace(lat_, lon_); lastEval_ = 0; recDue_ = true; }

bool Plotter::headingOk(float& deg, bool& fromGps) const {
  fromGps = false;
  if (ms_ - cmpOkMs_ < 3000 && cmp_.calibrated && !cmp_.calibrating) { deg = cmp_.trueHeading; return true; }
  if (gps_.valid && gps_.sogKnots >= 1.5f) { deg = gps_.cogDeg; fromGps = true; return true; }
  return false;
}

void Plotter::tick(const GpsFix& gps, const CompassState& compass, const SensorInputs& sen, const SyncProgress& sync,
                   uint16_t fails, const char* err, uint32_t ms) {
  ms_ = ms;
  moveBoat();  // also when no frame was drawn since the last position
  gps_ = gps; cmp_ = compass; sen_ = sen; sync_ = sync;
  syncFails_ = fails;
  strncpy(syncErr_, err ? err : "", sizeof syncErr_ - 1);
  if (compass.sensorReady) cmpOkMs_ = ms;

  // Clock: follow GPS time whenever it moves, otherwise keep counting.
  if (gps.timeValid) {
    const uint32_t e = epochOf(gps.year, gps.month, gps.day, gps.hourIst, gps.minuteIst, gps.secondIst) - 19800;
    if (e != lastGpsSec_) { lastGpsSec_ = e; epoch_ = e; epochMs_ = ms; }
  }
  if (epoch_ && ms - epochMs_ >= 1000) { const uint32_t s = (ms - epochMs_) / 1000; epoch_ += s; epochMs_ += s * 1000; }

  if (gps.valid) {
    if (everFix_ && !wasValid_) toast(T_GPS_BACK, 1);
    everFix_ = havePos_ = true;
    lat_ = gps.latitude; lon_ = gps.longitude;
    onFix();
    if (epoch_) gMarineFeatures.setTripStart(epoch_);
    const Route::Event ev = route_.update(lat_, lon_);
    if (ev == Route::LEG_DONE) { route_.update(lat_, lon_); toast(T_NEXT_PT, 1); saveState(true); }
    spdSum_ += gps.sogKnots; spdN_++;
  }
  if (wasValid_ && !gps.valid) lostMs_ = ms;
  wasValid_ = gps.valid;
  updateTrip();
  watchLimits();

  // one speed value per minute for the last-hour graph
  while (ms - spdMs_ >= 60000) {
    spdMs_ += 60000;
    memmove(spdHist_, spdHist_ + 1, 59);
    spdHist_[59] = spdN_ ? (uint8_t)fminf(254, spdSum_ / spdN_ * 10 + 0.5f) : 255;
    spdSum_ = 0; spdN_ = 0;
  }

  if (calWas_ && !compass.calibrating) calResult_ = compass.calibrated ? 1 : 2;
  calWas_ = compass.calibrating;
  if (lastEval_ == 0 || ms - lastEval_ >= 500) { lastEval_ = ms ? ms : 1; evaluate(); }
  saveState(false);
}

// Once a minute is enough. Without a clock the sun is unknown: day colours can always be read.
void Plotter::updateAutoTheme() {
  if (epoch_ / 60 == autoAt_) return;
  autoAt_ = epoch_ / 60;
  uint32_t rise = 0, set = 0;
  if (epoch_) sunTimes(lat_, lon_, epoch_, rise, set);
  autoTheme_ = epoch_ && (epoch_ < rise || epoch_ >= set) ? TH_NIGHT : TH_DAY;
}
void Plotter::evaluate() {
  if (set_.theme == TH_AUTO) updateAutoTheme();
  gWx.setPlace(lat_, lon_);
  updateRecommendation();
  landAhead_ = rockAhead_ = -1;
  if (gps_.valid && gps_.sogKnots > 1.5f) {
    // three minutes ahead at this speed, at least 400 m
    const float m = fmaxf(400, gps_.sogKnots * 0.5144f * 180), a = gps_.cogDeg * 0.01745329f;
    const GeoPt to = { lat_ + m * cosf(a) / 110570.0, lon_ + m * sinf(a) / (111320.0 * cos(lat_ * 0.01745329)) };
    float hb = 1e9f;
    for (int i = 0; i < LANDING_CENTRE_COUNT; i++)
      hb = fminf(hb, (float)NavMath::haversineDistanceMeters(lat_, lon_, kLandingCentres[i].lat, kLandingCentres[i].lon));
    if (hb > 700 && !chartIsLand(lat_, lon_)) landAhead_ = chartLandHit(here(), to);  // quiet inside harbours
    chartRocksNear(here(), to, 100, rockAhead_);
  }
  static MarineBundle b;  // the gate reads only the conditions
  b.conditions = SeaConditions();
  const bool old = wxOld();
  float v;
  if (!old && wxv(WX_WAVE, v)) { b.conditions.hasLiveWave = true; b.conditions.waveHeightM = v; }
  if (!old && wxv(WX_WIND, v)) { b.conditions.hasLiveWind = true; b.conditions.windSpeedKnots = v; }
  const WxStat wv = gWx.stat(WX_WAVE, epoch_, 0, 6), wd = gWx.stat(WX_WIND, epoch_, 0, 6);
  SafetyExtra x;
  x.compassOk = ms_ - cmpOkMs_ < 5000;
  x.wxPresent = gWx.has();
  x.wxStale = gWx.has() && epoch_ && old;
  x.officialLevel = gWx.warning(epoch_);
  x.officialText = gWx.has() ? gWx.pack().warnText : "";
  x.waveSoonM = wv.ok && !old ? wv.hi : -1;
  x.windSoonKt = wd.ok && !old ? wd.hi : -1;
  x.batteryPct = batteryPct();
  x.landAheadM = landAhead_;
  x.rockAheadM = rockAhead_;
  limitAlerts(x);
  gSafetyGate.evaluate(gps_, cmp_, b, true, (uint8_t)(syncFails_ > 255 ? 255 : syncFails_), syncErr_, set_.maxWaveM, set_.maxWindKnots,
                       gMarineFeatures.mob().active, gMarineFeatures.anchor().dragging, gMarineFeatures.anchor().currentDistM,
                       0, 0, false, ms_, &x);
  // A new critical alert takes over the screen once, whatever is open.
  if (view_ == V_ALERT || view_ == V_MOB || view_ == V_RESUME || view_ == V_CONFIRM) return;
  for (int i = 0; i < gSafetyGate.activeCount(); i++) {
    const SafetyAlertRecord* a = gSafetyGate.activeAt(i);
    const bool big = a->severity == SG_CRITICAL || a->code == SGC_LIMIT_CROSSED || a->code == SGC_MPA_ZONE;
    if (!big || a->acknowledged || a->code == SGC_MOB_ACTIVE) continue;
    alertCode_ = a->code;
    open(V_ALERT);
    break;
  }
}

void alertTexts(uint8_t code, bool everFix, Tx& t, Tx& a) {
  switch (code) {
    case SGC_MOB_ACTIVE:    t = T_MOB; a = T_MOB_BACK; break;
    case SGC_ANCHOR_DRAG:   t = T_ANCHOR_DRAG; a = T_D_ANCHOR; break;
    case SGC_GPS_LOST:      t = everFix ? T_GPS_LOST : T_GPS_SEARCH; a = T_D_GPS; break;
    case SGC_GPS_STALE:     t = T_GPS_LOST; a = T_D_GPS; break;
    case SGC_HDOP_DEGRADED: t = T_A_HDOP; a = T_D_HDOP; break;
    case SGC_HIGH_WAVE:     t = T_A_WAVE; a = T_D_SHELTER; break;
    case SGC_HIGH_WIND:     t = T_A_WIND; a = T_D_SHELTER; break;
    case SGC_OFFICIAL_WARN: t = T_A_OFFICIAL; a = T_D_OFFICIAL; break;
    case SGC_SEA_BUILDING:  t = T_A_BUILD; a = T_D_CARE; break;
    case SGC_WX_NONE:       t = T_A_WXNONE; a = T_D_SYNC; break;
    case SGC_WX_STALE:      t = T_A_WXOLD; a = T_D_SYNC; break;
    case SGC_COMPASS_FAULT: t = T_A_COMPASS; a = T_D_COMPASS; break;
    case SGC_LOW_BATTERY:   t = T_A_BATT; a = T_D_BATT; break;
    case SGC_LAND_AHEAD:    t = T_A_LAND; a = T_D_STEER; break;
    case SGC_ROCK_AHEAD:    t = T_A_ROCK; a = T_D_STEER; break;
    case SGC_MPA_ZONE:      t = T_B_IN_S; a = T_D_MPA; break;
    case SGC_LIMIT_CROSSED: t = T_B_CROSSED_S; a = T_B_D_LINE; break;
    case SGC_LIMIT_NEAR:    t = T_B_NEAR_S; a = T_B_D_LINE; break;
    case SGC_ZONE_NEAR:     t = T_B_NEAR_ZONE_S; a = T_D_MPA; break;
    case SGC_LIMIT_UNSURE:  t = T_B_UNSURE_S; a = T_B_D_UNSURE; break;
    case SGC_LIMIT_DATA:    t = T_B_DATA_S; a = T_D_SYNC; break;
    case SGC_SYNC_STALE:    t = T_A_SYNC; a = T_D_SYNC; break;
    default:                t = T_A_OTHER; a = T_SEEN; break;
  }
}
// The one alert shown in the strip under the status bar, on every screen.
const SafetyAlertRecord* Plotter::bandAlert() const {
  const SafetyAlertRecord* best = nullptr;
  int score = 0;
  for (int i = 0; i < gSafetyGate.activeCount(); i++) {
    const SafetyAlertRecord* r = gSafetyGate.activeAt(i);
    int s = 0;
    if (r->code == SGC_MOB_ACTIVE) s = 9;
    else if (r->severity == SG_CRITICAL) s = r->acknowledged ? 4 : 8;  // stays until it is really over
    else if (r->severity == SG_WARNING && !r->acknowledged)
      s = r->code == SGC_LAND_AHEAD || r->code == SGC_ROCK_AHEAD || r->code == SGC_LIMIT_CROSSED || r->code == SGC_MPA_ZONE ? 7 : r->code == SGC_GPS_LOST ? 6 : 5;
    if (s > score) { score = s; best = r; }
  }
  return best;
}
bool Plotter::bandOn() const { return view_ != V_ALERT && view_ != V_MOB && bandAlert() != nullptr; }

// ---------------------------------------------------------------- places
Place Plotter::home() const {
  Place p;
  if (set_.homeKind == 2) { p.lat = set_.homeLat; p.lon = set_.homeLon; p.kind = PK_HOME; return p; }
  p.lat = kLandingCentres[set_.homeIdx].lat; p.lon = kLandingCentres[set_.homeIdx].lon;
  p.kind = PK_HARBOUR; p.ref = set_.homeIdx;
  return p;
}
float Plotter::distTo(const Place& p) const { return (float)NavMath::haversineDistanceMeters(lat_, lon_, p.lat, p.lon); }
float Plotter::brgTo(const Place& p) const { return NavMath::computeTrueBearingDeg(lat_, lon_, p.lat, p.lon); }
Line Plotter::placeName(const Place& p) const {
  Line l;
  switch (p.kind) {
    case PK_HARBOUR: l.add(kHarbourName[p.ref % LANDING_CENTRE_COUNT]); break;
    case PK_MARK:    l.add(T_MY_MARK).fmt(" %d", p.ref + 1); break;
    case PK_FISH:    l = spotName((float)p.lat, (float)p.lon); break;
    case PK_MOB:     l.add(T_MOB_SHORT); break;
    case PK_HOME:    l.add(T_X_HOME); break;
    case PK_ROUTE:   l.add(T_ROUTE); if (route_.count() > 1) l.fmt(": %d ", route_.count()).add(T_ROUTE_PTS); break;
    default:         l.add(T_MAP_POINT); break;
  }
  return l;
}
// Route first, then home, marks, harbours and busy fishing areas, each by distance. The order is
// fixed while the list is open so a row cannot move under the cursor.
void Plotter::rebuildPlaces() {
  struct {
    Plotter* u;
    void sort(int a) {
      for (int i = a + 1; i < u->listN_; i++)
        for (int j = i; j > a && u->distTo(u->list_[j]) < u->distTo(u->list_[j - 1]); j--) {
          const Place t = u->list_[j]; u->list_[j] = u->list_[j - 1]; u->list_[j - 1] = t;
        }
    }
  } by = { this };
  listN_ = 0;
  if (route_.active()) { list_[0] = route_.target(); list_[0].kind = PK_ROUTE; listN_ = 1; }
  if (hasHome()) list_[listN_++] = home();
  int from = listN_;
  for (int i = 0; i < (int)MAX_WAYPOINTS; i++) {
    const WaypointSlot* w = gMarineFeatures.waypointAt((uint8_t)i);
    if (!w) continue;
    Place& p = list_[listN_++];
    p.lat = w->lat; p.lon = w->lon; p.kind = PK_MARK; p.ref = (int16_t)i;
  }
  by.sort(from);
  from = listN_;
  for (int i = 0; i < LANDING_CENTRE_COUNT; i++) {
    if (set_.homeKind == 1 && i == set_.homeIdx) continue;
    Place& p = list_[listN_++];
    p.lat = kLandingCentres[i].lat; p.lon = kLandingCentres[i].lon; p.kind = PK_HARBOUR; p.ref = (int16_t)i;
  }
  by.sort(from);
  from = listN_;
  for (int i = 0; i < gMarineStore.cellCount && listN_ < PLACE_MAX; i++) {
    const RuntimePhase4Cell& k = gMarineStore.cells[i];
    if (k.tier < 3 || chartIsLand(k.lat, k.lon)) continue;
    Place& p = list_[listN_++];
    p.lat = k.lat; p.lon = k.lon; p.kind = PK_FISH; p.ref = (int16_t)i;
  }
  by.sort(from);
  if (listN_ > from + 8) listN_ = from + 8;
}
bool Plotter::target(Place& p) const {
  const MobState& m = gMarineFeatures.mob();
  if (m.active) {
    p.lat = m.lat; p.lon = m.lon; p.kind = PK_MOB;
    return m.posKnown;
  }
  if (route_.active()) { p = route_.target(); return true; }
  return false;
}
void Plotter::startRoute(const Place& p, bool append) {
  if (append && route_.active()) {
    const bool ok = route_.append(p);
    toast(ok ? T_ADDED : T_ROUTE_FULL, ok ? 1 : 2);
    if (ok) { ex_.stage = EX_GOING; ex_.dest = p; }
  } else {
    route_.start(p, gps_.valid, lat_, lon_);
    const bool back = isHome(p);
    if (!back && (ex_.stage == EX_IDLE || ex_.stage == EX_HOME)) {  // a new trip: remember where it began
      ex_ = Expedition();
      if (gps_.valid) {
        ex_.hasStart = true; ex_.startLat = lat_; ex_.startLon = lon_;
        if (hasHome() && distTo(home()) < MATSYA_HOME_NEAR_M) { ex_.fromHome = true; ex_.homeAt = home(); }
      }
    }
    ex_.stage = back ? EX_HOMEWARD : EX_GOING;
    ex_.dest = p;
  }
  ex_.seen = true; arriveShow_ = false;
  arrival_.reset(); closing_.reset();
  frameSet_ = false; zoomMs_ = 0;
  if (gps_.valid) route_.update(lat_, lon_);
  saveState(true);
}

// ---------------------------------------------------------------- moving between screens
void Plotter::toast(Tx t, uint8_t kind) { toastText_ = t; toastKind_ = kind; toastUntil_ = ms_ + 3500; }

void Plotter::open(View v, bool root) {
  edit_ = false;
  if (root || v < V_ROOTS) { depth_ = 0; endSpots(); }
  else if (v != view_ && depth_ < 6) stack_[depth_++] = view_;
  if (v >= V_ROOTS) cur_[v] = 0;
  if (v == V_PLACES) { rebuildPlaces(); cur_[v] = 0; }
  if (v == V_PAN) { beginSpots(); panEW_ = false; underCross(); }
  if (v == V_WX_DETAIL) wxMode_ = 0;
  if (v == V_COMPASS) calResult_ = 0;
  if (v == V_CHECK) {
    const GeoPt a = here(), b = { pick_.lat, pick_.lon };
    checkLive_ = gps_.valid;  // without a position there is no line to check, and the screen says so
    checkOut_ = !chartCovers(b.lat, b.lon) || (checkLive_ && !chartCovers(a.lat, a.lon));
    checkLand_ = checkLive_ ? landOnWay(b.lat, b.lon) : -1;
    checkLimit_ = checkLive_ ? gLimits.onRoute(a, b, checkLimitM_) : gLimits.zoneAt(b.lat, b.lon);
    checkRocks_ = checkLive_ ? chartRocksNear(a, b, 300, checkRock_) : 0;
  }
  view_ = v;
}
void Plotter::back() {
  edit_ = false;
  if (view_ == V_COMPASS && cmp_.calibrating) host_->cancelCompassSetup();
  if (!depth_) { endSpots(); view_ = V_CHART; return; }
  view_ = stack_[--depth_];
  if (view_ < V_ROOTS || view_ >= V_EXP) endSpots();
  if (view_ == V_PAN) { if (sel_) { cLat_ = selLat_; cLon_ = selLon_; } underCross(); }
  if (view_ == V_SPOTS) fitSpot(false);
  if (view_ == V_PLACES) { rebuildPlaces(); if (cur_[V_PLACES] >= listN_) cur_[V_PLACES] = 0; }
}
uint32_t Plotter::frameMs() const {
  if (btn_ || mobPct_) return 120;
  if (view_ == V_EXP) return 250;
  if (view_ == V_STEER || view_ == V_MOB || view_ == V_COMPASS) return 200;
  if (view_ == V_CHART || view_ == V_PAN || view_ == V_SYNC || view_ == V_SPOTS || view_ == V_SPOT) return 500;
  return 1000;
}

int Plotter::menuCmds(uint8_t* o) const {
  int n = 0;
  o[n++] = CM_EXPLORE;
  if (!follow_) o[n++] = CM_CENTRE;
  if (route_.hasNext()) o[n++] = CM_NEXT;
  if (onTrip()) o[n++] = CM_STOP;
  o[n++] = CM_MARK;
  o[n++] = CM_HOME;
  o[n++] = CM_SPOTS;
  o[n++] = CM_LAYERS;
  o[n++] = CM_ANCHOR;
  return n;
}
void Plotter::runChart(uint8_t cmd) {
  switch (cmd) {
    case CM_EXPLORE: open(V_CHART, true); open(V_PAN); break;
    case CM_CENTRE: open(V_CHART, true); follow_ = true; break;
    case CM_MARK:
      back();
      if (!gps_.valid) toast(T_NEED_GPS, 2);
      else if (gMarineFeatures.addWaypoint(lat_, lon_, 0, "WPT", false) >= 0) toast(T_MARKED, 1);
      else toast(T_MARKS_FULL, 2);
      break;
    case CM_HOME: goHome(); break;
    case CM_NEXT: route_.next(lat_, lon_); if (gps_.valid) route_.update(lat_, lon_); saveState(true); back(); break;
    case CM_STOP: confirm_ = CF_STOP; open(V_CONFIRM); break;
    case CM_SPOTS: open(V_SPOTSET); break;
    case CM_LAYERS: open(V_LAYERS); break;
    case CM_ANCHOR: open(V_ANCHOR); break;
  }
}

enum ActCmd : uint8_t { AC_GO, AC_ADD, AC_SHOW, AC_HOME, AC_DELETE, AC_NEXT, AC_STOP };
int Plotter::actCmds(uint8_t* o) const {
  int n = 0;
  if (pick_.kind == PK_ROUTE) {
    o[n++] = AC_SHOW;
    if (route_.hasNext()) o[n++] = AC_NEXT;
    o[n++] = AC_STOP;
    return n;
  }
  o[n++] = AC_GO;
  if (route_.active()) o[n++] = AC_ADD;
  o[n++] = AC_SHOW;
  if ((pick_.kind == PK_HARBOUR || pick_.kind == PK_MARK || pick_.kind == PK_MAP) && !(hasHome() && isHome(pick_))) o[n++] = AC_HOME;
  if (pick_.kind == PK_MARK) o[n++] = AC_DELETE;
  return n;
}
void Plotter::rowAct(int i, Row& r) {
  static const Tx k[] = { T_GO_THERE, T_ADD_ROUTE, T_SHOW_MAP, T_SET_HOME, T_DELETE, T_NEXT_PT, T_STOP_ROUTE };
  uint8_t o[8];
  actCmds(o);
  r.a.add(k[o[i]]);
}

static int16_t wrapSel(int v, int n) { return (int16_t)(n <= 0 ? 0 : (v % n + n) % n); }

void Plotter::key(Key k) {
  if (k == K_NONE) return;
  if (k == K_MOB) {  // works from every screen, whatever is open
    if (resume_) { resume_ = false; gMarineFeatures.restoreTrip(savedTrip_); route_ = savedRoute_; ex_ = savedEx_; }
    gMarineFeatures.triggerMob(gps_, ms_);
    if (cmp_.calibrating) host_->cancelCompassSetup();
    open(V_MOB, true);
    lastEval_ = 0;
    return;
  }
  if (view_ == V_RESUME) {
    if (k == K_OK) {
      gMarineFeatures.restoreTrip(savedTrip_);
      route_ = savedRoute_;
      ex_ = savedEx_;
      TrackBlob& t = sBuf.track;
      if (readBlob(host_, "track", t) && t.n <= MAX_TRACK_POINTS) for (uint32_t i = 0; i < t.n; i++) gMarineFeatures.restoreTrackPoint(t.p[i]);
      resume_ = false;
      toast(T_RESUMED, 1);
    } else if (k == K_PAGE) finishTrip();
    else return;
    open(onTrip() ? V_EXP : V_CHART, true);
    return;
  }
  if (view_ == V_ALERT) {
    if (k == K_OK || k == K_PAGE) { gSafetyGate.acknowledge(alertCode_); back(); lastEval_ = 0; }
    return;
  }
  if (k == K_OK && bandOn() && view_ != V_CONFIRM) {
    // the first OK belongs to the alert strip: "seen"
    const SafetyAlertRecord* a = bandAlert();
    if (a->code != SGC_MOB_ACTIVE && !a->acknowledged) { gSafetyGate.acknowledge(a->code); return; }
    if (a->code == SGC_MOB_ACTIVE && (view_ < V_ROOTS || view_ == V_EXP)) { open(V_MOB); return; }
  }
  if (k == K_PAGE_HOLD) { if (cmp_.calibrating) host_->cancelCompassSetup(); open(V_CHART, true); return; }
  if (k == K_PAGE) {
    if (edit_) edit_ = false;
    else if (view_ == V_EXP) expKey(k);
    else if (view_ == V_OPTIONS && onTrip()) open(V_EXP, true);  // the trip is one more page while it lasts
    else if (view_ < V_ROOTS) open((View)((view_ + 1) % V_ROOTS), true);
    else back();
    return;
  }
  const int step = k == K_UP ? -1 : k == K_DOWN ? 1 : 0;
  int16_t& cur = cur_[view_];
  uint8_t o[10];
  switch (view_) {
    case V_CHART:
      if (k == K_UP && zoom_ > 0) zoom_--;
      if (k == K_DOWN && zoom_ < ZOOMS - 1) zoom_++;
      if (k == K_OK) {
        if (onTrip()) open(V_EXP, true);
        else if (cardTop() < 286 && recState_ == RS_OK) pickSpot(rec_);
        else explore(false);
      }
      if (k == K_OK_HOLD) open(V_CHART_MENU);
      break;
    case V_SPOTS: case V_SPOT: spotKey(k); break;
    case V_PAN: panKey(k); break;
    case V_CHART_MENU: { const int n = menuCmds(o); cur = wrapSel(cur + step, n); if (k == K_OK) runChart(o[cur]); break; }
    case V_EXP: expKey(k); break;
    case V_EXP_MENU: { const int n = expCmds(o); cur = wrapSel(cur + step, n); if (k == K_OK) runTrip(o[cur]); break; }
    case V_HOME: homeKey(k); break;
    case V_BORDERS: {
      const int n = gLimits.count() + 1;
      cur = wrapSel(cur + step, n);
      if (k == K_OK) open(cur == n - 1 ? V_BLOG : V_BORDER);
      break;
    }
    case V_BORDER: cur_[V_BORDERS] = wrapSel(cur_[V_BORDERS] + step, gLimits.count()); break;
    case V_BLOG: cur = wrapSel(cur + step, (int)watch_.log().n); break;
    case V_STEER: if (k == K_OK) { if (onTrip()) open(V_EXP, true); else open(V_PLACES, true); } break;
    case V_WX:
      cur = wrapSel(cur + step, G_COUNT);
      if (k == K_OK) open(V_WX_DETAIL);
      if (k == K_OK_HOLD) open(V_SYNC);
      break;
    case V_WX_DETAIL: cur_[V_WX] = wrapSel(cur_[V_WX] + step, G_COUNT); if (k == K_OK) wxMode_ = (uint8_t)((wxMode_ + 1) % 3); break;
    case V_DATA: cur = wrapSel(cur + step, DATA_PAGES); if (k == K_OK) open(V_DATA_DETAIL); break;
    case V_DATA_DETAIL:
      cur_[V_DATA] = wrapSel(cur_[V_DATA] + step, DATA_PAGES);
      if (k == K_OK_HOLD && cur_[V_DATA] == 0) { confirm_ = CF_NEW_TRIP; open(V_CONFIRM); }
      if (k == K_OK && cur_[V_DATA] == 4 && histN_ > 5) cur = cur ? 0 : 5;
      break;
    case V_PLACES: {
      cur = wrapSel(cur + step, listN_);
      if (k != K_OK || !listN_) break;
      pick_ = list_[cur];
      const int spot = pick_.kind == PK_FISH ? spotFind((float)pick_.lat, (float)pick_.lon) : -1;
      if (spot >= 0) openSpot(spot); else open(V_ACT);
      break;
    }
    case V_ACT: {
      const int n = actCmds(o);
      cur = wrapSel(cur + step, n);
      if (k != K_OK) break;
      switch (o[cur]) {
        case AC_GO: open(V_CHECK); break;
        case AC_ADD: startRoute(pick_, true); back(); break;
        case AC_SHOW: cLat_ = pick_.lat; cLon_ = pick_.lon; follow_ = false; open(V_CHART, true); break;
        case AC_HOME:
          if (pick_.kind == PK_HARBOUR) { set_.homeKind = 1; set_.homeIdx = (uint8_t)pick_.ref; }
          else { set_.homeKind = 2; set_.homeLat = pick_.lat; set_.homeLon = pick_.lon; }
          ex_.fromHome = false;
          changed(); back(); toast(T_X_HOME_SAVED, 1);
          break;
        case AC_DELETE: confirm_ = CF_DELETE; open(V_CONFIRM); break;
        case AC_NEXT: route_.next(lat_, lon_); if (gps_.valid) route_.update(lat_, lon_); saveState(true); back(); break;
        case AC_STOP: confirm_ = CF_STOP; open(V_CONFIRM); break;
      }
      break;
    }
    case V_CHECK: {
      const bool bad = checkBad();
      const int spot = pick_.kind == PK_FISH ? spotFind((float)pick_.lat, (float)pick_.lon) : -1;
      if (k == K_UP && spot >= 0) { openSpot(spot); break; }
      if (k == K_DOWN && spot >= 0) { selectSpot(spot); explore(true); break; }
      if ((k == K_OK && !bad) || (k == K_OK_HOLD && bad)) { if (spot >= 0) { selectSpot(spot); saveSpotChoice(); } startRoute(pick_, false); open(V_EXP, true); follow_ = true; }
      break;
    }
    case V_ANCHOR: {
      const AnchorWatchState& a = gMarineFeatures.anchor();
      if (step) { gMarineFeatures.adjustAnchorRadius(-step * 10.0f); set_.anchorRadiusM = a.radiusM; changed(); }
      if (k == K_OK) {
        if (a.active) gMarineFeatures.stopAnchorWatch();
        else if (!gMarineFeatures.startAnchorWatch(gps_, set_.anchorRadiusM, ms_)) toast(T_NEED_GPS, 2);
      }
      break;
    }
    case V_MOB: if (k == K_OK_HOLD) { confirm_ = CF_MOB; open(V_CONFIRM); } break;
    case V_CONFIRM:  // only a hold confirms; a stray press does nothing
      if (k != K_OK_HOLD) break;
      if (confirm_ == CF_NEW_TRIP) { finishTrip(); toast(T_SAVED_TRIP, 1); back(); }
      else if (confirm_ == CF_DELETE) { gMarineFeatures.deleteWaypoint((uint8_t)pick_.ref, false); open(V_PLACES, true); }
      else if (confirm_ == CF_STOP) { endTrip(); saveState(true); open(V_CHART, true); }
      else { gMarineFeatures.clearMob(); lastEval_ = 0; open(V_CHART, true); }
      break;
    case V_ALERTS: {
      const int n = gSafetyGate.activeCount();
      cur = wrapSel(cur + step, n);
      if (k == K_OK && n) { alertCode_ = gSafetyGate.activeAt(cur)->code; if (alertCode_ == SGC_MOB_ACTIVE) open(V_MOB); else open(V_ALERT); }
      break;
    }
    case V_SYNC:
      if (k == K_OK && !sync_.active) host_->startSync();
      if (k == K_UP && !sync_.active) { open(V_WIFI); host_->wifiSetup(true); }
      break;
    case V_WIFI: break;  // everything is done on the phone; leaving the screen closes the network
    case V_COMPASS:
      if (k != K_OK) break;
      if (cmp_.calibrating) host_->cancelCompassSetup();
      else { calResult_ = 0; host_->startCompassSetup(); }
      break;
    default: optionKey(k); break;
  }
}

// ---------------------------------------------------------------- frame
constexpr int CHECK_Y = 146;  // where the map of the route check ends

void Plotter::prepare() {
  moveBoat();
  if (view_ == V_EXP) {
    expFrame(expTop(), EXP_Y);
    nMark_ = 0;  // no predictions on this map: only the way there
    chartLabels();
    return;
  }
  if (view_ == V_ALERT && limitAlert()) {  // the boat and the border, under the words
    const int i = limitOf(alertCode_);
    const float km = i >= 0 ? fmaxf(0.2f, watch_.at(i).dist / 1000) : 5;
    nMark_ = 0;
    chartSetup(0, LIMIT_Y, SCR_W, 286 - LIMIT_Y, bLat_, bLon_, fminf(80, 38 / km));
    chartLabels();
    return;
  }
  if (view_ == V_CHART || view_ == V_PAN || view_ == V_SPOTS || view_ == V_SPOT) {
    const int y = view_ == V_CHART ? top() + 30 : top(), y1 = view_ == V_CHART ? cardTop() : view_ == V_SPOT ? DETAIL_Y : PANEL_Y;
    chartSetup(0, y, SCR_W, y1 - y, follow_ ? bLat_ : cLat_, follow_ ? bLon_ : cLon_, kZoom[zoom_]);
    spotMarks();
    chartLabels();
  } else if (view_ == V_CHECK) {
    nMark_ = 0;
    const int h = CHECK_Y - top();
    const double la = checkLive_ ? lat_ : pick_.lat, lo = checkLive_ ? lon_ : pick_.lon;
    const float dy = fmaxf(0.1f, (float)fabs(la - pick_.lat) * 110.57f), dx = fmaxf(0.1f, (float)fabs(lo - pick_.lon) * 105.6f);
    chartSetup(0, top(), SCR_W, h, (la + pick_.lat) / 2, (lo + pick_.lon) / 2, checkLive_ ? fminf(60, fminf((h - 44) / dy, 170 / dx)) : 3);
    chartLabels();
  }
}

void Plotter::draw(Canvas& c) {
  if (view_ != V_CHART && view_ != V_PAN && view_ != V_SPOTS && view_ != V_SPOT && view_ != V_EXP) c.rect(0, 0, SCR_W, SCR_H, th().bg);
  uint8_t o[10];
  switch (view_) {
    case V_CHART: case V_PAN: case V_SPOTS: case V_SPOT: drawChart(c); break;
    case V_SPOTSET: list(c, top(), spotRows(), cur_[view_], 29, &Plotter::rowSpotSet); break;
    case V_EXP: drawExp(c); break;
    case V_EXP_MENU: list(c, top(), expCmds(o), cur_[view_], 34, &Plotter::rowExp); break;
    case V_HOME: drawHome(c); break;
    case V_BORDERS: drawBorders(c); break;
    case V_BORDER: drawBorder(c); break;
    case V_BLOG:
      if (watch_.log().n) list(c, top(), (int)watch_.log().n, cur_[view_], 44, &Plotter::rowLog);
      else c.text(120, 140, F18, th().mute, T_B_NO_LOG, AL_CENTER, 220);
      break;
    case V_STEER: drawSteer(c); break;
    case V_WX: drawWx(c); break;
    case V_WX_DETAIL: drawWxDetail(c); break;
    case V_DATA: drawData(c); break;
    case V_DATA_DETAIL: drawDataDetail(c); break;
    case V_PLACES: list(c, top(), listN_, cur_[view_], 40, &Plotter::rowPlace); break;
    case V_OPTIONS: list(c, top(), 13, cur_[view_], 30, &Plotter::rowOption); break;
    case V_CHART_MENU: list(c, top(), menuCmds(o), cur_[view_], 32, &Plotter::rowChartMenu); break;
    case V_ACT: {
      const int y = top();
      c.text(12, y + 18, F24, th().ink, placeName(pick_), AL_LEFT, 216);
      Line l;
      if (havePos_) {
        char b[20];
        fDist(b, sizeof b, distTo(pick_));
        l.add(b).fmt("  %03d\xC2\xB0", (int)lroundf(brgTo(pick_)) % 360);
      } else l.add(T_NEED_GPS);
      c.text(12, y + 42, F18, th().mute, l, AL_LEFT, 216);
      list(c, y + 60, actCmds(o), cur_[view_], 38, &Plotter::rowAct);
      break;
    }
    case V_CHECK: drawCheck(c); break;
    case V_LAYERS: list(c, top(), 10, cur_[view_], 29, &Plotter::rowLayer); break;
    case V_UNITS: list(c, top(), 5, cur_[view_], 42, &Plotter::rowUnit); break;
    case V_LIMITS: list(c, top(), 2, cur_[view_], 54, &Plotter::rowLimit); break;
    case V_DEVICE: list(c, top(), 8, cur_[view_], 32, &Plotter::rowDevice); break;
    case V_ALERTS:
      if (gSafetyGate.activeCount()) list(c, top(), gSafetyGate.activeCount(), cur_[view_], 46, &Plotter::rowAlert);
      else c.text(120, 140, F18, th().mute, T_NO_ALERTS, AL_CENTER, 220);
      break;
    case V_SYNC: drawSync(c); break;
    case V_WIFI: drawWifi(c); break;
    case V_COMPASS: drawCompass(c); break;
    case V_ANCHOR: drawAnchor(c); break;
    case V_ALERT: if (limitAlert()) drawLimitAlert(c); else drawAlert(c); break;
    case V_MOB: drawMob(c); break;
    case V_CONFIRM: drawConfirm(c); break;
    case V_RESUME: drawResume(c); break;
    default: break;
  }
  status(c);
  band(c);
  toastBox(c);

  const Line none, up(T_UP), dn(T_DOWN), bk(T_BACK);
  switch (view_) {
    case V_CHART: case V_STEER: case V_WX: case V_DATA: case V_PLACES: case V_OPTIONS: toolbar(c); break;
    case V_EXP:
      if (ex_.there() && !ex_.seen) keys(c, "+", "\xE2\x88\x92", ex_.stage == EX_HOME ? T_X_FINISH : T_X_HOME, T_X_STAY);
      else keys(c, "+", "\xE2\x88\x92", ex_.stage == EX_HOMEWARD ? T_STEER : ex_.stage == EX_HOME ? T_X_FINISH : T_X_HOME, T_MENU);
      break;
    case V_HOME: keys(c, up, dn, T_SELECT, bk); break;
    case V_BORDER: case V_BLOG: keys(c, up, dn, none, bk); break;
    case V_PAN: keys(c, panEW_ ? Line(T_W) : Line(T_N), panEW_ ? Line(T_E) : Line(T_S), T_SELECT, bk); break;
    case V_SPOTS: keys(c, up, dn, T_SELECT, bk); break;
    case V_WX_DETAIL: keys(c, up, dn, wxMode_ == 0 ? T_GRAPH : wxMode_ == 1 ? T_PAST : T_NOW, bk); break;
    case V_DATA_DETAIL: keys(c, up, dn, cur_[V_DATA] == 4 && histN_ > 5 ? Line("...") : none, bk); break;
    case V_SPOT: keys(c, up, dn, goingToSpot() ? T_STOP : T_GO, bk); break;
    case V_CHECK: {
      const bool spot = pick_.kind == PK_FISH && spotFind((float)pick_.lat, (float)pick_.lon) >= 0;
      keys(c, spot ? Line(T_DETAILS) : none, spot ? Line(T_OTHERS) : none, T_GO, bk);
      break;
    }
    case V_LAYERS: case V_UNITS: case V_SPOTSET: keys(c, up, dn, T_CHANGE, bk); break;
    case V_LIMITS: keys(c, up, dn, edit_ ? Line("OK") : Line(T_CHANGE), bk); break;
    case V_DEVICE: keys(c, up, dn, none, bk); break;
    case V_WIFI: keys(c, none, none, none, bk); break;
    case V_SYNC: keys(c, sync_.active ? none : Line(T_WIFI_NAME), none, sync_.active ? none : Line(T_SYNC), bk); break;
    case V_COMPASS: keys(c, none, none, cmp_.calibrating ? T_STOP : T_START, bk); break;
    case V_ANCHOR: keys(c, "+", "\xE2\x88\x92", gMarineFeatures.anchor().active ? T_STOP : T_START, bk); break;
    case V_ALERT: keys(c, none, none, T_SEEN, none); break;
    case V_MOB: keys(c, none, none, "OK", T_CHART); break;
    case V_CONFIRM: keys(c, none, none, "OK", T_NO); break;
    case V_RESUME: keys(c, none, none, T_YES, T_NO); break;
    default: keys(c, up, dn, T_OPEN, bk); break;
  }
}

void Plotter::ageText(Line& l, uint32_t s) const {
  if (s < 120) { l.add(T_NOW_WORD); return; }
  if (s < 7200) l.fmt("%u ", (unsigned)(s / 60)).add(T_MINS);
  else if (s < 172800) l.fmt("%u ", (unsigned)(s / 3600)).add(T_HOURS);
  else l.fmt("%u ", (unsigned)(s / 86400)).add(T_DAYS);
  l.add(" ").add(T_AGO);
}

}  // namespace mui
