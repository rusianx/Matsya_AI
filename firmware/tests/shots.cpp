// Writes every screen as a PPM picture: shots <folder> [mr]
#include <stdio.h>
#include <string.h>
#include <string>
#include "../sim/sim.h"
using namespace mui;
static Sim s;
static Color px[SCR_W * SCR_H];
static std::string dir;
static void shot(const char* n) {
  s.render(px);
  FILE* f = fopen((dir + "/" + n + ".ppm").c_str(), "wb");
  fprintf(f, "P6 240 320 255\n");
  for (Color c : px) { const unsigned char b[3] = { (unsigned char)((c >> 11) * 255 / 31), (unsigned char)((c >> 5 & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31) }; fwrite(b, 1, 3, f); }
  fclose(f);
}
static void press(uint8_t b, uint32_t t = 80) { s.buttons(b); s.step(t); s.buttons(0); s.step(120); }
static void hush() { for (int i = 0; i < 5; i++) { for (int k = 0; k < 5 && s.ui.view() == V_ALERT; k++) press(B_OK); gSafetyGate.acknowledgeAll(); s.step(600); } }
static void put(double la, double lo, uint32_t t = 8000) { s.lat = la; s.lon = lo; s.speedKt = s.throttleKt = 0; s.step(t); }
// The trip and the boundaries: shots <folder> <en|mr> <theme> trip
static int trip(MarineSettings m) {
  static WxPack p; makeSampleWeather(p, s.epoch, 1, 10); gWx.load(&p, sizeof p); s.ui.weatherChanged();
  SpotMeta q = gMarineStore.meta; q.predictedAt = s.epoch - 3600; q.inputsStale = false; q.synced = true; gMarineStore.meta = q; s.ui.spotsChanged(false);
  s.step(6000); hush(); s.ui.show(V_HOME); shot("t00_home"); s.ui.show(V_CHART); press(B_OK); shot("t01_check"); press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 1000); hush();
  s.autoSteer = true; s.throttleKt = 9; s.step(600000); hush(); shot("t02_going"); press(B_PAGE); shot("t03_menu"); press(B_PAGE); s.ui.show(V_CHART); shot("t04_chart"); s.ui.show(V_EXP);
  s.gpsMode = GPS_LOST; s.step(3000); shot("t05_lost"); s.gpsMode = GPS_OK; s.step(3000); hush();
  const Place d = s.ui.trip().dest; put(d.lat - 0.006, d.lon - 0.004); hush(); shot("t06_close"); s.gpsMode = GPS_WEAK; put(d.lat, d.lon); hush(); shot("t07_weak"); s.gpsMode = GPS_OK; s.step(9000); hush(); shot("t08_reached"); press(B_PAGE); shot("t09_staying"); s.step(5000); hush(); shot("t09b_staying");
  m = s.ui.settings(); m.homeKind = 1; m.homeIdx = 0; s.ui.setSettings(m); press(B_OK); shot("t10_return_q"); press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 1000); s.throttleKt = 9; s.step(900000); hush(); shot("t11_returning");
  put(s.ui.trip().dest.lat, s.ui.trip().dest.lon); hush(); shot("t12_home");
  m.homeKind = 2; m.homeLat = 18.6; m.homeLon = 72.75; s.ui.setSettings(m); press(B_OK); s.ui.show(V_CHART); shot("t13_home_mark"); s.ui.show(V_HOME); shot("t14_home_set");
  put(16.030, 73.440); hush(); s.ui.show(V_CHART); s.ui.setZoom(3); shot("b00_malvan"); s.ui.setZoom(5); shot("b01_malvan"); put(16.045, 73.462); shot("b02_core"); press(B_OK); s.step(800); shot("b03_next"); hush(); s.ui.show(V_CHART); shot("b04_band");
  s.ui.show(V_BORDERS); shot("b05_list"); press(B_OK); for (int i = 0; i < gLimits.count(); i++) { char n[24]; snprintf(n, 24, "b1%d_page", i); shot(n); press(B_DOWN); } s.ui.show(V_BLOG); shot("b20_log");
  put(19.10, 72.97); shot("b21_thane"); hush(); s.ui.show(V_CHART); s.ui.setZoom(5); shot("b22_thane_chart"); put(18.9, 72.2); hush(); s.ui.show(V_CHART); for (int z = 5; z < ZOOMS; z++) { s.ui.setZoom(z); char n[24]; snprintf(n, 24, "b3%d_lines", z); shot(n); }
  put(22.9, 67.9); hush(); put(23.2, 67.6); shot("b40_pakistan"); press(B_OK); s.step(900); s.ui.show(V_CHART); shot("b41_pak_chart"); s.ui.show(V_EXP); s.ui.show(V_ALERTS); shot("b42_alerts");
  s.ui.show(V_OPTIONS); shot("b50_options"); s.ui.show(V_LAYERS); shot("b51_layers"); gLimits.clear(); s.ui.limitsChanged(); s.step(1500); s.ui.show(V_BORDERS); shot("b52_nodata");
  printf("overflow %d %s\n", gTextOverflows, gTextOverflowLast);
  return 0;
}
int main(int argc, char** argv) {
  dir = argv[1];
  const uint32_t E = 1795000000u;  // 2026-11-18 09:06 IST
  s.boot(E, 18.62, 72.80);
  MarineSettings m = s.ui.settings();
  m.marathi = argc > 2 && !strcmp(argv[2], "mr");
  if (argc > 3) m.theme = (uint8_t)(argv[3][0] - '0');
  s.ui.setSettings(m);
  if (argc > 4) return trip(m);
  s.render(px); shot("00_boot_nogps");
  static WxPack p; makeSampleWeather(p, E, 1.3f, 13); gWx.load(&p, sizeof p);
  s.throttleKt = 7; s.wantHeading = 200; s.driftKt = 0.6f; s.driftDeg = 340;
  for (int i = 0; i < 40; i++) { s.wantHeading = 200 + (i % 8) * 8; s.step(60000); } for (int i = 0; i < 4 && gSafetyGate.unackedCount(); i++) { gSafetyGate.acknowledgeAll(); s.step(600); } s.ui.show(V_CHART);
  shot("01_chart");
  for (int z = 0; z < ZOOMS; z++) { s.ui.show(V_CHART); s.ui.setZoom(z); char n[24]; snprintf(n, 24, "02_zoom%d", z); shot(n); }
  s.ui.setZoom(4);
  press(B_OK, 900); shot("05_menu"); press(B_OK); press(B_UP); press(B_UP); shot("06_pan"); press(B_OK); shot("07_act"); press(B_OK); shot("08_check"); press(B_OK); press(B_OK, 900); s.autoSteer = true; s.step(30000); s.ui.show(V_STEER); shot("09_steer"); s.ui.show(V_CHART); shot("10_chart_route");
  s.autoSteer = false; s.wantHeading += 50; s.step(8000); s.ui.show(V_STEER); shot("11_steer_off");
  s.gpsMode = GPS_LOST; s.step(2000); shot("12_steer_lost"); s.step(9000); s.ui.show(V_CHART); shot("13_chart_lost"); s.gpsMode = GPS_OK; s.step(2000); press(B_OK); s.ui.show(V_WX); s.step(4000); shot("14_wx");
  for (int g = 0; g < G_COUNT; g++) for (int k = 0; k < 2; k++) { s.ui.show(V_WX); s.ui.setWxPage(g, k); s.ui.show(V_WX_DETAIL); s.ui.setWxPage(g, k); char n[24]; snprintf(n, 24, "2%d_wx%d", g, k); shot(n); }
  s.ui.show(V_DATA); shot("30_data");
  for (int g = 0; g < DATA_PAGES; g++) { s.ui.show(V_DATA_DETAIL); s.ui.setDataPage(g); char n[24]; snprintf(n, 24, "3%d_data", g + 1); shot(n); }
  s.ui.show(V_CHART); s.ui.setZoom(6); shot("a0_spots_old"); press(B_OK); shot("a1_choose"); press(B_OK); shot("a1_check_old"); press(B_UP); for (int k = 0; k < 5; k++) { s.ui.setSpotPage(k); char n[24]; snprintf(n, 24, "a2_detail%d", k); shot(n); }
  s.ui.show(V_SPOTSET); shot("a3_filters");
  { SpotMeta q = gMarineStore.meta; q.predictedAt = s.epoch - 3600; q.inputsStale = false; q.synced = true; q.syncedAt = s.epoch; q.pfzIssued = s.epoch; q.pfzUntil = s.epoch + 86400; q.zonesSent = PFZ_SAMPLE_COUNT; gMarineStore.meta = q;
    gMarineStore.pfzCount = PFZ_SAMPLE_COUNT; s.ui.spotsChanged(true); s.step(5000); }
  for (int z = 5; z < ZOOMS; z++) { s.ui.show(V_CHART); s.ui.setZoom(z); char n[24]; snprintf(n, 24, "a4_fresh%d", z); shot(n); }
  s.ui.show(V_CHART); press(B_OK); press(B_DOWN); press(B_OK); press(B_OK, 900);  // stop the earlier route
  s.lat = 18.2; s.lon = 72.7; s.throttleKt = 0; s.step(4000); gSafetyGate.acknowledgeAll(); s.step(4000);
  for (int z = 4; z < 9; z++) { s.ui.show(V_CHART); s.ui.setZoom(z); char n[24]; snprintf(n, 24, "r0_rec%d", z); shot(n); }
  s.ui.setZoom(6); press(B_OK); shot("r1_check"); press(B_DOWN); shot("r2_explore"); press(B_OK, 900); shot("r3_cross"); press(B_UP); press(B_UP); press(B_OK, 900); shot("r4_cross_sea"); press(B_PAGE);
  press(B_OK); press(B_OK); if (s.ui.view() == V_CHECK) press(B_OK, 900); s.throttleKt = 8; s.autoSteer = true; s.step(900000); s.ui.show(V_CHART); s.ui.setZoom(6); shot("r5_going");
  press(B_OK); press(B_OK); press(B_OK, 900); s.throttleKt = 0; s.gpsMode = GPS_LOST; s.step(8000); gSafetyGate.acknowledgeAll(); s.step(600); s.ui.show(V_CHART); shot("r6_nogps"); press(B_OK); press(B_OK); shot("r7_check_nogps"); s.gpsMode = GPS_OK; s.step(5000); s.ui.show(V_CHART);
  gMarineStore.meta.chlAt = 1792065600; for (int i = 0; i < gMarineStore.cellCount; i++) gMarineStore.cells[i].chlX100 = 83;
  s.ui.show(V_WX); s.ui.setWxPage(G_SKY, 0); s.ui.show(V_WX_DETAIL); s.ui.setWxPage(G_SKY, 0); shot("a5_sky"); s.ui.show(V_CHART); press(B_OK); press(B_OK); s.ui.setSpotPage(2); shot("a6_water"); s.ui.show(V_CHART);
  s.ui.show(V_PLACES); shot("40_places"); press(B_OK); shot("41_act");
  s.ui.show(V_OPTIONS); shot("50_options");
  static const View v[] = { V_LAYERS, V_UNITS, V_LIMITS, V_DEVICE, V_SYNC, V_COMPASS, V_ANCHOR, V_ALERTS, V_RESUME, V_CONFIRM };
  for (int i = 0; i < 10; i++) { s.ui.show(v[i]); char n[24]; snprintf(n, 24, "6%d_v%d", i, v[i]); shot(n); }
  s.ui.show(V_CHART); makeSampleWeather(p, s.epoch, 2.9f, 27); gWx.load(&p, sizeof p); s.step(2000); shot("70_alert"); press(B_OK); s.step(1000); shot("71_alert2"); press(B_OK); s.step(800); s.ui.show(V_CHART); shot("72_chart_crit"); s.ui.show(V_WX); shot("73_wx_crit");
  s.ui.show(V_CHART); s.buttons(B_UP | B_DOWN); s.step(900); shot("80_mob_hold"); s.step(1200); s.buttons(0); s.step(40000); shot("81_mob"); press(B_PAGE); shot("82_chart_mob"); s.ui.show(V_STEER); shot("83_steer_mob");
  gWx.clear(); s.step(1000); s.ui.show(V_WX); shot("90_wx_none"); s.ui.show(V_WX_DETAIL); s.ui.setWxPage(1, 0); shot("91_wind_none"); s.ui.setWxPage(0, 0); shot("92_temp_none"); s.ui.setWxPage(1, 1); shot("93_graph_none");
  printf("overflow %d %s\n", gTextOverflows, gTextOverflowLast);
}
