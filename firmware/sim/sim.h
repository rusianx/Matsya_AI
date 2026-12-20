#pragma once
// A boat, a GPS, a compass and four buttons around the real plotter code.
// Used by the browser simulator (WebAssembly) and by firmware/tests.
#include "../src/plotter/ui.h"
#include "shim/Preferences.h"

enum GpsMode { GPS_OK, GPS_LOST, GPS_WEAK };

class Sim : public mui::Host {
 public:
  Sim() {}
  // Switch on. Saved data in gSimStore is picked up like flash after a power cut.
  void boot(uint32_t epoch, double lat, double lon);
  void step(uint32_t dtMs);              // real code runs in 100 ms steps
  void buttons(uint8_t mask) { raw = mask; }
  void render(mui::Color* rgb565);       // full 240x320 frame, drawn in the same 80-row strips

  // Host
  void startSync() override { syncAsked = true; sync = SyncProgress(); sync.active = true; sync.pct = 5; }
  void startCompassSetup() override { cmp.calibrating = true; cmp.calProgressPct = 0; turned = 0; }
  void cancelCompassSetup() override { cmp.calibrating = false; }
  void saveSettings(const MarineSettings& s) override { write("cfg", &s, sizeof s); }
  bool read(const char* n, void* p, size_t sz) override;
  bool write(const char* n, const void* p, size_t sz) override { if (storeFails) return false; gSimStore[n].assign((const char*)p, sz); return true; }
  bool wifiSetup(bool on) override { wifi.active = on; strcpy(wifi.ap, "Matsya-A1B2"); strcpy(wifi.pass, "40718265"); return on; }
  const mui::WifiSetup& wifiState() override { return wifi; }
  mui::WifiSetup wifi;
  uint32_t freeMemory() override { return 0; }
  bool storage(uint32_t& total, uint32_t& used) override { total = 896 * 1024; used = 8192; for (auto& f : gSimStore) used += (f.second.size() + 4095) / 4096 * 4096; return true; }
  bool storeFails = false;
  void syncDone(bool ok, const char* err);

  // what the panel next to the screen changes
  float throttleKt = 0, wantHeading = 270;
  bool autoSteer = false, compassFitted = true;
  int gpsMode = GPS_OK;
  mui::SensorInputs sensors;
  float driftKt = 0, driftDeg = 0;

  // truth
  double lat = 0, lon = 0;
  float heading = 270, speedKt = 0, turned = 0;
  uint32_t ms = 0, epoch = 0;
  uint16_t fails = 0;
  char err[40] = "";
  bool syncAsked = false;
  uint8_t raw = 0;
  GpsFix gps;
  CompassState cmp;
  SyncProgress sync;
  mui::Buttons btn;
  mui::Plotter ui;

 private:
  void move(float dt);
  uint32_t msAcc = 0, stepAcc = 0, gpsMs = 0;
};

// A made-up but plausible pack for trying the screens. Always carries the demo flag.
void makeSampleWeather(mui::WxPack& p, uint32_t epoch, float waveM, float windKt);
