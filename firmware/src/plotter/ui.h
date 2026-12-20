#pragma once
// The Matsya chartplotter: everything between the sensors and the pixels.
// The ESP32 app (app.cpp) and the PC simulator (firmware/sim) both run this class unchanged.
//
//   tick()    feed the latest GPS / compass / sync state, a few times a second
//   key()     one button event
//   prepare() once per frame, then draw() once per 80-row strip
#include <math.h>
#include "../config.h"
#include "../marine_features.h"
#include "../marine_store.h"
#include "../safety_gate.h"
#include "../settings_store.h"
#include "buttons.h"
#include "chart_data.h"
#include "expedition.h"
#include "gfx.h"
#include "limits.h"
#include "recommend.h"
#include "route.h"
#include "spots.h"
#include "theme.h"
#include "units.h"
#include "weather.h"
#include "wifi_list.h"

namespace mui {

// Readings that need extra hardware. NAN = not fitted or not answering.
struct SensorInputs {
  float batteryV, waterC, engineC, batteryC;
  SensorInputs() : batteryV(NAN), waterC(NAN), engineC(NAN), batteryC(NAN) {}
};

// What the platform must provide.
class Host {
 public:
  virtual ~Host() {}
  virtual void startSync() = 0;
  virtual void startCompassSetup() = 0;
  virtual void cancelCompassSetup() = 0;
  virtual void saveSettings(const MarineSettings& s) = 0;
  virtual bool read(const char* name, void* p, size_t n) = 0;         // false unless exactly n bytes
  virtual bool write(const char* name, const void* p, size_t n) = 0;  // must replace atomically
  virtual bool wifiSetup(bool on) { (void)on; return false; }  // opens or closes the setup network
  virtual const WifiSetup& wifiState() { static const WifiSetup none; return none; }
  virtual uint32_t freeMemory() = 0;
  virtual bool storage(uint32_t& total, uint32_t& used) = 0;  // bytes; false when there is no working flash storage
};

enum View : uint8_t {
  V_CHART, V_STEER, V_WX, V_DATA, V_PLACES, V_OPTIONS, V_ROOTS,
  V_PAN = V_ROOTS, V_CHART_MENU, V_ACT, V_CHECK, V_WX_DETAIL, V_DATA_DETAIL, V_LAYERS, V_UNITS, V_LIMITS,
  V_DEVICE, V_SYNC, V_COMPASS, V_ANCHOR, V_ALERTS, V_ALERT, V_MOB, V_CONFIRM, V_RESUME, V_SPOTS, V_SPOT, V_SPOTSET,
  V_EXP, V_EXP_MENU, V_HOME, V_BORDERS, V_BORDER, V_BLOG, V_WIFI, V_COUNT
};
enum LblKind : uint8_t { L_HBR, L_TOWN, L_SOUND, L_MARK, L_SPOT, L_LIMIT };
enum WxGroup : uint8_t { G_TEMP, G_WIND, G_WAVE, G_SWELL, G_CURRENT, G_SKY, G_COUNT };
enum Confirm : uint8_t { CF_NEW_TRIP, CF_DELETE, CF_MOB, CF_STOP };
enum TripCmd : uint8_t { EM_STEER, EM_CHART, EM_NEXT, EM_DETAIL, EM_BORDERS, EM_HOME, EM_SET_HOME, EM_STOP };
enum ChartCmd : uint8_t { CM_EXPLORE, CM_CENTRE, CM_MARK, CM_HOME, CM_NEXT, CM_STOP, CM_LAYERS, CM_ANCHOR, CM_SPOTS };

struct TripRecord { uint32_t start, totalSec, movingSec; float metres, maxKt; };
constexpr int HIST_MAX = 10, ZOOMS = 10, LABELS = 72, PLACE_MAX = 64, DATA_PAGES = 5;
constexpr int CARD_Y = 236, PANEL_Y = 214, DETAIL_Y = 150, EXP_Y = 222, LIMIT_Y = 180;  // where the map ends: above the card, while exploring, above a spot's details, on a trip; where it starts under a boundary warning
constexpr int NEAR_MAX = 8;  // exploring steps through this many nearby predictions, and as many zones
extern const float kZoom[ZOOMS];  // pixels per km
extern const Tx kHarbourName[LANDING_CENTRE_COUNT];

class Plotter {
 public:
  void begin(Host* host, const MarineSettings& settings, uint32_t ms);
  void tick(const GpsFix& gps, const CompassState& compass, const SensorInputs& sensors, const SyncProgress& sync,
            uint16_t syncFailures, const char* syncError, uint32_t ms);
  void key(Key k);
  void setButtons(uint8_t down, uint8_t mobPct) { btn_ = down; mobPct_ = mobPct; }
  void prepare();
  void draw(Canvas& c);
  uint32_t frameMs() const;  // how often this screen needs redrawing

  void setClock(uint32_t epoch);  // from a sync, used until GPS gives the time
  void weatherChanged();          // a new pack was loaded into gWx
  void spotsChanged(bool fromSync);  // gMarineStore holds new predictions; fromSync also saves them
  void limitsChanged();           // gLimits holds other boundary data
  void wifiSaved(const char* ssid, const char* pass, const char* url);  // from the setup page
  void setDemo(bool on) { demo_ = on; }  // the simulator: marks every screen

  // for the simulator and tests
  View view() const { return view_; }
  const Route& route() const { return route_; }
  uint32_t epoch() const { return epoch_; }
  int cursor() const { return cur_[view_]; }
  const MarineSettings& settings() const { return set_; }
  void show(View v) { open(v, true); }
  void setSettings(const MarineSettings& s) { set_ = s; applySettings(); }
  void setWxPage(int group, int mode) { cur_[V_WX] = (int16_t)group; wxMode_ = (uint8_t)mode; }
  void setDataPage(int p) { cur_[V_DATA] = (int16_t)p; }
  void setZoom(int z) { zoom_ = (uint8_t)z; }
  int zoom() const { return zoom_; }
  bool following() const { return follow_; }
  int tripsSaved() const { return histN_; }
  struct SpotMark { int16_t x, y, i; uint8_t n; bool old, sel, rec; };  // n > 1: a group
  int marks() const { return nMark_; }
  const SpotMark& mark(int k) const { return mark_[k]; }
  int spotsShown() const;  // after the filters
  int spotChosen() const { return sel_ ? spotFind(selLat_, selLon_) : -1; }
  void chooseSpot(int i) { selectSpot(i); }
  void setSpotPage(int p) { cur_[V_SPOT] = (int16_t)p; }
  int recommended() const { return rec_; }  // spot index or -1
  RecState recommendState() const { return recState_; }
  uint32_t rankings() const { return recRuns_; }
  const Place& picked() const { return pick_; }
  int spotsInOrder() const { return nOrder_; }
  int spotInOrder(int k) const { return k < nOrder_ ? order_[k] : -1; }
  const Expedition& trip() const { return ex_; }
  const LimitWatch& watch() const { return watch_; }
  void boatOnScreen(float& x, float& y) const { project(bLat_, bLon_, x, y); }
  void pointOnScreen(double lat, double lon, float& x, float& y) const { project(lat, lon, x, y); }
  bool hasHome() const { return set_.homeKind != 0; }
  Place home() const;  // only when hasHome()

 private:
  // ---- state
  Host* host_ = nullptr;
  MarineSettings set_;
  GpsFix gps_;
  CompassState cmp_;
  SensorInputs sen_;
  SyncProgress sync_;
  uint16_t syncFails_ = 0;
  char syncErr_[40] = "";
  uint32_t ms_ = 0, epoch_ = 0, epochMs_ = 0, lastGpsSec_ = 0, lastEval_ = 0, lastSave_ = 0, lastTrackSave_ = 0, cmpOkMs_ = 0;
  bool demo_ = false, everFix_ = false, havePos_ = false, wasValid_ = false, calWas_ = false;
  double lat_ = 18.6416, lon_ = 72.8722;  // last known position; drawn as the boat only when havePos_
  uint8_t btn_ = 0, mobPct_ = 0;

  View view_ = V_CHART, stack_[6];
  uint8_t depth_ = 0;
  int16_t cur_[V_COUNT] = {};
  bool edit_ = false, resume_ = false;
  uint8_t zoom_ = 6, wxMode_ = 0, confirm_ = 0, alertCode_ = 0, calResult_ = 0;
  bool follow_ = true, panEW_ = false;
  double cLat_ = 0, cLon_ = 0;  // chart centre when not following
  Place pick_;                  // the place an action menu or route check is about
  Place list_[PLACE_MAX];
  int listN_ = 0;
  float checkLand_ = -1, checkRock_ = -1;
  int checkRocks_ = 0;
  bool checkOut_ = false, checkLive_ = false;
  Route route_;
  float landAhead_ = -1, rockAhead_ = -1;
  Tx toastText_ = T_OFF;
  uint8_t toastKind_ = 0;
  uint32_t toastUntil_ = 0;

  uint8_t spdHist_[60];  // knots x 10, one per minute, 255 = no GPS; newest last
  float spdSum_ = 0;
  uint16_t spdN_ = 0;
  uint32_t spdMs_ = 0;
  TripRecord hist_[HIST_MAX];
  uint8_t histN_ = 0;
  TripStats savedTrip_;
  Route savedRoute_;

  // ---- fishing spots
  int16_t valid_[SPOT_MAX], order_[2 * NEAR_MAX];  // spot indexes: on charted water; the nearby ones in Up/Down order
  int nValid_ = 0, nOrder_ = 0, nMark_ = 0;
  SpotMark mark_[SPOT_MAX];
  bool sel_ = false, spotMode_ = false, notSaved_ = false;
  float selLat_ = 0, selLon_ = 0;  // by position, so the choice survives a new prediction
  double refLat_ = 0, refLon_ = 0;  // "nearby" is measured from here: the boat, or the cross
  int16_t rec_ = -1;                // the recommended spot
  RecState recState_ = RS_EMPTY;
  SpotSafety recWhy_ = SS_UNKNOWN;
  bool recDue_ = true, recLive_ = false, recClock_ = false;
  uint32_t recMs_ = 0, recRuns_ = 0;
  double recAtLat_ = 0, recAtLon_ = 0;

  // ---- the trip: expedition.h decides, ui_expedition.cpp shows
  Expedition ex_, savedEx_;
  Arrival arrival_;
  ClosingSpeed closing_;
  bool arriveShow_ = false;             // reached while another screen was open: show it as soon as possible
  double bLat_ = 0, bLon_ = 0;          // where the boat is drawn: on its way from the last real fix to the newest
  double bFromLat_ = 0, bFromLon_ = 0;
  uint32_t fixMs_ = 0, fixGap_ = 1000, fixSeen_ = 0, lostMs_ = 0;
  bool frameSet_ = false;               // the trip map stands still while the boat moves over it
  double frLat_ = 0, frLon_ = 0;
  uint8_t frZoom_ = 0;
  uint32_t zoomMs_ = 0;                 // last time the skipper zoomed by hand; 0 = the plotter chooses

  // ---- boundaries
  LimitWatch watch_;
  int8_t shownLimit_[4] = { -1, -1, -1, -1 };  // the boundary behind each kind of warning on the screen
  int checkLimit_ = -1;                 // the straightest way there meets this one
  float checkLimitM_ = 0;

  struct { bool follow; uint8_t zoom; double lat, lon; } keep_ = { true, 6, 0, 0 };  // the chart view to return to

  // ---- chart frame
  struct Lbl { int16_t x, y, w; uint8_t font, kind; int16_t ref; } lbl_[LABELS];
  int lblN_ = 0;
  int chX_ = 0, chY_ = 0, chW_ = 240, chH_ = 236;
  float mx_ = 0, my_ = 0, kx_ = 1, ky_ = 1, ppk_ = 1;

  const Theme& th() const { return theme(set_.theme == TH_AUTO ? autoTheme_ : set_.theme); }
  uint8_t autoTheme_ = TH_DAY;
  uint32_t autoAt_ = 0;
  void updateAutoTheme();

  // ---- ui_core.cpp
  void open(View v, bool root = false);
  void back();
  void toast(Tx t, uint8_t kind = 0);  // 0 plain, 1 good, 2 problem
  void evaluate();
  const SafetyAlertRecord* bandAlert() const;
  bool bandOn() const;
  int top() const { return bandOn() ? 46 : 20; }
  void changed() { applySettings(); host_->saveSettings(set_); }
  void applySettings();
  void saveState(bool force);
  void finishTrip();
  void loadState();
  void startRoute(const Place& p, bool append);
  bool headingOk(float& deg, bool& fromGps) const;
  GeoPt here() const { GeoPt g = { lat_, lon_ }; return g; }
  void rebuildPlaces();
  bool isHome(const Place& p) const;
  void goHome();      // always through the question
  bool checkBad() const { return checkLand_ >= 0 || checkOut_ || (checkLimit_ >= 0 && gLimits.area(checkLimit_).kind == LK_INTL); }
  Line placeName(const Place& p) const;
  bool target(Place& p) const;  // person overboard first, then the active route point
  float distTo(const Place& p) const;
  float brgTo(const Place& p) const;
  int menuCmds(uint8_t* out) const;
  int actCmds(uint8_t* out) const;
  void runChart(uint8_t cmd);
  void ageText(Line& l, uint32_t sec) const;

  // ---- widgets.cpp
  void status(Canvas& c);
  void toolbar(Canvas& c);
  void keys(Canvas& c, const Line& up, const Line& down, const Line& ok, const Line& page);
  void band(Canvas& c);
  void toastBox(Canvas& c);
  struct Row {
    Line a, b, sub;
    float brg;     // >= 0 draws a direction arrow
    bool more;     // opens another page
    Row() : brg(-1), more(false) {}
  };
  typedef void (Plotter::*RowFn)(int i, Row& r);
  void list(Canvas& c, int y0, int count, int sel, int rowH, RowFn fn);
  // big value over a small label, centred on x within w
  void value(Canvas& c, int x, int y, int w, const Line& v, const Line& label, FontId f = F24);
  void gauge(Canvas& c, int cx, int cy, int r, float frac, Color col);
  // compass ring turned so `up` degrees is at the top; arrow in true degrees when show
  void dial(Canvas& c, int cx, int cy, int r, float up, float arrow, Color col, bool show);
  struct Series { float v[24]; bool ok[24]; Color col; Tx name; };
  void graph(Canvas& c, int y, int h, const Series* s, int ns, float limit, int dec, uint32_t firstUtc, bool bars, float minSpan);

  // ---- ui_chart.cpp
  void project(double lat, double lon, float& x, float& y) const;
  void chartSetup(int x, int y, int w, int h, double lat, double lon, float ppk);
  void addLabel(int x, int y, uint8_t font, uint8_t kind, int ref, int off = 9);  // off: from the symbol to its label
  Line labelText(uint8_t kind, int ref) const;
  void chartLabels();
  void chartBase(Canvas& c);
  void chartOverlay(Canvas& c, const Place* pick);
  void drawMap(Canvas& c);
  void drawChart(Canvas& c);
  void drawCheck(Canvas& c);
  void drawBoat(Canvas& c, float x, float y, bool live);
  void drawPin(Canvas& c, const Place& p, int num, bool now);
  void rowChartMenu(int i, Row& r);

  // ---- ui_recommend.cpp
  void updateRecommendation();
  SpotSafety spotSafety(double lat, double lon) const;
  Line safetyText(SpotSafety s) const;
  float landOnWay(double lat, double lon) const;
  void drawStar(Canvas& c, float x, float y) const;
  void drawRecPointer(Canvas& c) const;
  int cardTop() const;
  void drawCard(Canvas& c);

  // ---- ui_expedition.cpp
  void onFix();
  void moveBoat();
  void moveBoatFrom(bool jump);
  void updateTrip();
  void endTrip();
  bool onTrip() const { return ex_.stage != EX_IDLE; }
  Place tripPlace() const;
  void expFrame(int y0, int y1);
  int expTop() const;
  void expKey(Key k);
  int expCmds(uint8_t* out) const;
  void runTrip(uint8_t cmd);
  void drawExp(Canvas& c);
  void rowExp(int i, Row& r);
  void homeKey(Key k);
  void drawHome(Canvas& c);
  void rowHome(int i, Row& r);
  Line homeName() const;

  // ---- ui_limits.cpp
  void watchLimits();
  void limitAlerts(SafetyExtra& x);
  void drawLimits(Canvas& c);
  void limitLabels();
  Tx limitTitle(uint8_t code, bool brief) const;
  int limitOf(uint8_t code) const;
  bool limitAlert() const { return alertCode_ == SGC_MPA_ZONE || (alertCode_ >= SGC_LIMIT_CROSSED && alertCode_ <= SGC_LIMIT_UNSURE); }
  void drawLimitAlert(Canvas& c);
  Line limitState(int i) const;
  void rowBorder(int i, Row& r);
  void rowLog(int i, Row& r);
  void drawBorders(Canvas& c);
  void drawBorder(Canvas& c);
  void saveLimitLog();  // in ui_core.cpp, with the other saved state
  void loadLimitLog();

  // ---- ui_spots.cpp
  bool spotShown(int i) const;
  bool spotOld(int i) const;
  void orderSpots();
  void orderSpots(double lat, double lon) { refLat_ = lat; refLon_ = lon; orderSpots(); }
  int spotPos() const;
  int ringed() const;
  void selectSpot(int i);
  void beginSpots();
  void endSpots();
  void fitSpot(bool force);
  void explore(bool next);
  void crossMode(bool on);
  void underCross();
  void pickSpot(int i);
  void panKey(Key k);
  void openSpot(int i);
  void spotKey(Key k);
  bool goingToSpot() const;
  Line spotName(float lat, float lon) const;
  void spotMarks();
  void drawSpotIcon(Canvas& c, int x, int y, uint8_t level, bool old, int n) const;
  Line chlText(int cell, bool date) const;
  int cellAround(double lat, double lon) const;
  void drawSpotCells(Canvas& c);
  void drawSpotMarks(Canvas& c);
  void spotAgeChip(Canvas& c);
  void spotAge(Line& l) const;
  void drawExplorePanel(Canvas& c);
  void drawSpotDetail(Canvas& c);
  int spotRows() const;
  void rowSpotSet(int i, Row& r);
  void spotSetKey(int i);
  bool saveSpots();  // these three are in ui_core.cpp, next to the other saved state
  void saveSpotChoice();
  void loadSpots();

  // ---- ui_steer.cpp
  void drawSteer(Canvas& c);
  void drawMob(Canvas& c);
  void arrow(Canvas& c, int cx, int cy, float deg, float k, Color col);

  // ---- ui_weather.cpp
  void drawWx(Canvas& c);
  void drawWxDetail(Canvas& c);
  void wxFooter(Canvas& c, int y);
  // The hour whose weather is shown. With no clock (no GPS time since power on) it is the hour of the
  // sync: the values are still shown, but wxOld() stays true, so they are never used or called current.
  uint32_t wxTime() const { return epoch_ ? epoch_ : gWx.has() ? gWx.pack().generated : 0; }
  bool wxv(WxVar v, float& out) const { const uint32_t e = wxTime(); return e && gWx.at(v, e, out); }
  Line wxText(WxVar v, int dec, const char* unit) const;
  float wxConv(WxVar v, float x) const;
  void wxGraph(Canvas& c, int group, int y);
  Color levelColor(float v, float lim, Color base) const;
  Tx levelText(bool ok, float v, float lim) const;
  bool wxOld() const { return !gWx.has() || !epoch_ || gWx.stale(epoch_); }
  void tempCard(Canvas& c, int y, int h, Tx name, bool ok, float v, const Line& src, bool old);

  // ---- ui_data.cpp
  void drawData(Canvas& c);
  void drawDataDetail(Canvas& c);
  void drawSensors(Canvas& c, int y);
  void drawPosition(Canvas& c, int y);
  void drawTrip(Canvas& c, int y);
  void drawSpeed(Canvas& c, int y);
  void speedLine(Canvas& c, int x, int y, int w, int h, float top, bool fill);
  void rowHistory(int i, Row& r);
  float batteryPct() const;

  // ---- ui_options.cpp
  void rowPlace(int i, Row& r);
  void rowAct(int i, Row& r);
  void rowOption(int i, Row& r);
  void rowLayer(int i, Row& r);
  void rowUnit(int i, Row& r);
  void rowLimit(int i, Row& r);
  void rowDevice(int i, Row& r);
  void rowAlert(int i, Row& r);
  bool* layer(int i);
  void optionKey(Key k);
  void drawSync(Canvas& c);
  void drawWifi(Canvas& c);
  void drawCompass(Canvas& c);
  void drawAnchor(Canvas& c);
  void drawAlert(Canvas& c);
  void drawConfirm(Canvas& c);
  void drawResume(Canvas& c);
};

void alertTexts(uint8_t code, bool everFix, Tx& title, Tx& action);

}  // namespace mui
