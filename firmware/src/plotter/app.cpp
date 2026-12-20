// The plotter on the ESP32: display, buttons, GPS, compass, flash storage and Wi-Fi sync around
// the portable UI in ui_core.cpp. Built by [env:esp32_matsya]; the older screens keep main.cpp.
#ifdef ARDUINO
#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <WiFi.h>

#include "../data_sync.h"
#include "../nav_engine.h"
#include "flash_store.h"
#include "ui.h"

// Optional 12 V battery sensor: a resistor divider into an ADC1 pin (34, 35, 36 or 39).
// Left at -1 the screen says "Sensor unavailable" instead of showing a number.
#ifndef PIN_BATTERY_ADC
#define PIN_BATTERY_ADC -1
#endif
#ifndef BATTERY_DIVIDER
#define BATTERY_DIVIDER 5.0f  // e.g. 40k over 10k
#endif

#include "wifi_setup.h"

using namespace mui;

namespace {

TFT_eSPI tft;
NavEngine nav;
DataSyncManager syncer;
MarineBundle bundle;
MarineSettings cfg;
SyncProgress progress;
Plotter ui;
SensorInputs sensors;
constexpr size_t STRIP_BYTES = SCR_W * STRIP_H * sizeof(Color);
Color* strip = nullptr;  // on the heap: 38 KB does not fit beside the static data
uint32_t shown[SCR_H / STRIP_H];  // hash of each strip as last sent to the display
bool fsOk = false;

// ---------------------------------------------------------------- storage
class FlashHost : public Host {
 public:
  void startSync() override {
    if (syncer.isSyncRunning()) return;
    wifiSetupStop();
    syncer.setNetworks(wifiKnown());
    progress = SyncProgress();
    progress.active = syncer.startAsyncSync(cfg);
  }
  bool wifiSetup(bool on) override { if (on && !syncer.isSyncRunning()) return wifiSetupStart(cfg.syncUrl); wifiSetupStop(); return false; }
  const WifiSetup& wifiState() override { return wifiSetupState(); }
  void startCompassSetup() override { nav.startCompassCalibration(); }
  void cancelCompassSetup() override { nav.cancelCompassCalibration(); }
  void saveSettings(const MarineSettings& s) override { cfg = s; SettingsStore::save(cfg); }
  bool read(const char* name, void* p, size_t n) override {
    if (!fsOk) return false;
    File f = LittleFS.open(String("/") + name, "r");
    return f && f.size() == n && f.read((uint8_t*)p, n) == n;
  }
  // Write beside the old file, then swap: a power cut leaves either the old or the new one.
  bool write(const char* name, const void* p, size_t n) override {
    if (!fsOk) return false;
    const StoreResult r = storeWrite(LittleFS, (String("/") + name).c_str(), p, n);
    if (r != STORE_OK) Serial.printf("[FS] %s (%u B) not saved: %s\n", name, (unsigned)n, r == STORE_FULL ? "flash full" : "write failed");
    return r == STORE_OK;
  }
  bool storage(uint32_t& total, uint32_t& used) override {
    if (!fsOk) return false;
    total = LittleFS.totalBytes(); used = LittleFS.usedBytes();
    return true;
  }
  uint32_t freeMemory() override { return ESP.getFreeHeap(); }
} host;

bool loadWeather() {
  uint8_t* b = (uint8_t*)malloc(sizeof(WxPack));
  const bool ok = b && host.read("wx", b, sizeof(WxPack)) && gWx.load(b, sizeof(WxPack));
  free(b);
  return ok;
}
// The boundaries of the last sync, when they are newer than the ones in this firmware.
void loadLimits() {
  if (!fsOk) return;
  File f = LittleFS.open("/limits", "r");
  const size_t n = f ? f.size() : 0;
  if (!n || n > LIMITS_MAX_BYTES) return;
  uint8_t* b = (uint8_t*)malloc(n);
  if (b && f.read(b, n) == n) gLimits.loadNewer(b, n);  // checks everything
  free(b);
}

// ---------------------------------------------------------------- buttons
// Scanned by a small task so a press is never missed while a frame is being drawn.
QueueHandle_t keyQueue;
volatile uint8_t btnDown = 0, mobPct = 0;

void buttonTask(void*) {
  static Buttons b;
  static const uint8_t pin[4] = { PIN_BTN_PREV, PIN_BTN_NEXT, PIN_BTN_LOCK, PIN_BTN_PAGE_SYNC };
  TickType_t t = xTaskGetTickCount();
  for (;;) {
    uint8_t raw = 0;
    for (int i = 0; i < 4; i++) if (digitalRead(pin[i]) == LOW) raw |= 1 << i;
    const uint32_t ms = millis();
    const Key k = b.poll(raw, ms);
    btnDown = b.down();
    mobPct = b.mobPct(ms);
    if (k == K_MOB) xQueueSendToFront(keyQueue, &k, 0);  // ahead of anything still waiting
    else if (k != K_NONE) xQueueSend(keyQueue, &k, 0);
    vTaskDelayUntil(&t, pdMS_TO_TICKS(10));
  }
}

// ---------------------------------------------------------------- display
void drawFrame() {
  const uint32_t t0 = micros();
  uint32_t push = 0;
  int sent = 0;
  ui.prepare();
  for (int i = 0; i < SCR_H / STRIP_H; i++) {
    Canvas c(strip, i * STRIP_H, STRIP_H);
    ui.draw(c);
    uint32_t h = 2166136261u;
    const uint32_t* w = reinterpret_cast<const uint32_t*>(strip);
    for (size_t k = 0; k < STRIP_BYTES / 4; k++) h = (h ^ w[k]) * 16777619u;
    if (h == shown[i]) continue;  // nothing changed here: leave the display alone
    const uint32_t t1 = micros();
    SpiBusGuard bus(SPI_DEV_TFT, 250);
    if (!bus.acquired()) continue;
    tft.pushImage(0, i * STRIP_H, SCR_W, STRIP_H, strip);
    shown[i] = h;
    sent++;
    push += micros() - t1;
  }
  static uint32_t lastLog = 0;
  if (millis() - lastLog > 10000) {
    lastLog = millis();
    Serial.printf("[UI] view %d: draw %u ms, push %u ms (%d strips), heap %u, largest %u\n", ui.view(),
                  (unsigned)((micros() - t0 - push) / 1000), (unsigned)(push / 1000), sent, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  }
}

void readSensors(uint32_t ms) {
#if PIN_BATTERY_ADC >= 0
  static uint32_t last = 0;
  if (last && ms - last < 2000) return;
  last = ms;
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_BATTERY_ADC);
  const float v = mv / 16000.0f * BATTERY_DIVIDER;
  sensors.batteryV = v > 5 && v < 18 ? v : NAN;  // outside this the wire is off, not the battery flat
#else
  (void)ms;
#endif
}

void pollSync(uint32_t ms) {
  bool ok = false;
  const bool done = syncer.pollAsyncSync(bundle, progress, ok);
  if (done) {
    size_t n = 0;
    uint8_t* p = syncer.takeWeather(n);
    if (p && gWx.load(p, n)) {
      host.write("wx", p, n);
      ui.weatherChanged();
    }
    free(p);
    p = syncer.takeLimits(n);
    if (p && gLimits.loadNewer(p, n)) {
      host.write("limits", p, n);
      ui.limitsChanged();
    }
    free(p);
    if (syncer.serverEpoch()) ui.setClock(syncer.serverEpoch());
    if (syncer.takeSpotsArrived()) ui.spotsChanged(true);  // saves them to flash too
  } else if (cfg.autoSyncEnabled && cfg.wifiSsid[0] && !syncer.isSyncRunning() && !wifiSetupState().active) {
    const int shift = syncer.consecutiveFailures() > 3 ? 3 : syncer.consecutiveFailures();
    uint32_t wait = (uint32_t)cfg.syncRetryMin << shift;
    if (wait > 240) wait = 240;
    if (ms - syncer.lastAttemptMs() >= wait * 60000UL) host.startSync();
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("\nMatsya chartplotter %s\n", FIRMWARE_VERSION);
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);  // radios stay off at sea
  // Bluetooth is never started. Not calling btStop() keeps esp32-hal-bt out of
  // the link, so the core releases the Bluetooth memory at boot (needed for https).
  initSpiBusArbitration();

  strip = (Color*)heap_caps_malloc(STRIP_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_32BIT);
  if (!strip) { Serial.println("[UI] no memory for the screen"); delay(3000); ESP.restart(); }

  static const uint8_t pin[4] = { PIN_BTN_PREV, PIN_BTN_NEXT, PIN_BTN_LOCK, PIN_BTN_PAGE_SYNC };
  for (uint8_t p : pin) pinMode(p, INPUT_PULLUP);
  keyQueue = xQueueCreate(8, sizeof(Key));

  SettingsStore::load(cfg);
  {
    Preferences first;  // daylight colours the first time this version runs; later choices are kept
    if (first.begin("matsya_ui", false)) {
      if (!first.getBool("init", false)) {
        cfg.theme = TH_DAY;
        cfg.showGrid = false;
        SettingsStore::save(cfg);
        first.putBool("init", true);
      }
      first.end();
    }
  }
  {
    SpiBusGuard bus(SPI_DEV_TFT);
    tft.init();
    tft.invertDisplay(MATSYA_TFT_INVERT != 0);
    tft.setRotation(0);
    tft.setSwapBytes(true);
    tft.fillScreen(TFT_BLACK);
  }
  fsOk = LittleFS.begin(true);
  if (!fsOk) Serial.println("[FS] no flash storage: trips will not survive a power cut");

  for (const char* p : { DL_BUNDLE, DL_WEATHER, DL_LIMITS }) if (fsOk && LittleFS.exists(p)) LittleFS.remove(p);  // a sync cut short
  wifiLoad(cfg);
  {
    // Wi-Fi name, password and address are kept in NVS. A build with different ones must win over those.
    const char* const net[] = { MATSYA_WIFI_SSID, MATSYA_WIFI_PASS, MATSYA_SYNC_URL };
    uint32_t h = 0;
    for (const char* s : net) h = h * 31 + crc32(s, strlen(s));
    Preferences p;
    if (p.begin("matsya_ui", false)) {
      if (p.getUInt("net", 0) != h) {
        if (*net[0]) { strlcpy(cfg.wifiSsid, net[0], sizeof cfg.wifiSsid); strlcpy(cfg.wifiPass, net[1], sizeof cfg.wifiPass); wifiUse(net[0], net[1]); }
        strlcpy(cfg.syncUrl, net[2], sizeof cfg.syncUrl);
        SettingsStore::save(cfg);
        p.putUInt("net", h);
      }
      p.end();
    }
  }
  syncer.begin(bundle);
  // Built-in predictions first; ui.begin() replaces them with the last synced ones from flash.
  gMarineStore.initFromEmbeddedFallback();
  gMarineStore.pfzCount = 0;  // the built-in INCOIS points are only examples
  nav.setMagneticDeclination(cfg.magDeclinationDeg);
  nav.setMaxHdopWarning(cfg.maxHdopWarn);
  Serial2.setRxBufferSize(1024);  // a whole second of GPS text
  nav.begin();
  gMarineFeatures.begin(syncer.isSdReady(), cfg.anchorRadiusM);
  loadWeather();
  loadLimits();
  ui.begin(&host, cfg, millis());
  ui.setDemo(gWx.demo());
  ui.weatherChanged();
  {
    uint32_t total = 0, used = 0;
    host.storage(total, used);
    const SpotMeta& m = gMarineStore.meta;
    Serial.printf("[Data] %u cells, %u INCOIS zones, %u named spots (%s), weather %s, flash %u of %u KB used\n", gMarineStore.cellCount, gMarineStore.pfzCount,
                  gMarineStore.namedCount, m.synced ? "last sync" : "built in", gWx.has() ? "stored" : "none", (unsigned)(used / 1024), (unsigned)(total / 1024));
    Serial.printf("[Data] %d boundaries (%s), HOME %s\n", gLimits.count(), gLimits.builtIn() ? "built in" : "last sync", cfg.homeKind ? "set" : "not set");
  }
  xTaskCreatePinnedToCore(buttonTask, "buttons", 2560, nullptr, 3, nullptr, 1);
}

void loop() {
  static uint32_t lastTick = 0, lastFrame = 0;
  const uint32_t ms = millis();
  nav.update();
  readSensors(ms);
  pollSync(ms);
  if (wifiSetupState().active) {
    WifiNet w;
    char url[sizeof cfg.syncUrl];
    if (wifiSetupLoop(w, url, sizeof url)) ui.wifiSaved(w.ssid, w.pass, url);
    if (ui.view() != V_WIFI && ui.view() != V_ALERT) wifiSetupStop();
  }
#ifdef MATSYA_BENCH  // test builds only: the four buttons over USB (u d o p)
  while (Serial.available()) {
    const int ch = Serial.read();
    const Key bk = ch == 'u' ? K_UP : ch == 'd' ? K_DOWN : ch == 'o' ? K_OK : ch == 'p' ? K_PAGE : K_NONE;
    if (bk != K_NONE) xQueueSend(keyQueue, &bk, 0);
    if (ch == 's') ui.show(V_SYNC);
    if (ch == 'h') { MarineSettings t = cfg; strlcpy(t.syncUrl, "https://render.com/", sizeof t.syncUrl); syncer.setNetworks(wifiKnown()); progress = SyncProgress(); progress.active = syncer.startAsyncSync(t); }  // TLS through GlobalSign, not saved
    if (ch == 'j' && wifiKnown().n) WiFi.begin(wifiKnown().net[0].ssid, wifiKnown().net[0].pass);  // the setup page on the normal network
    if (ch == 'i') Serial.printf("[Bench] view %d, %s, heap %u, lowest %u, largest %u\n", ui.view(), WiFi.localIP().toString().c_str(), (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  }
#endif

  Key k;
  bool pressed = false;
  while (xQueueReceive(keyQueue, &k, 0) == pdTRUE) { ui.key(k); pressed = true; }
  static uint8_t wasDown = 0;
  const uint8_t down = btnDown;
  if (down != wasDown) { wasDown = down; pressed = true; }
  ui.setButtons(down, mobPct);

  if (pressed || ms - lastTick >= 100) {
    lastTick = ms;
    gMarineFeatures.update(nav.gps(), syncer.isSdReady(), ms);
    ui.tick(nav.gps(), nav.compass(), sensors, progress, syncer.consecutiveFailures(), syncer.lastError(), ms);
  }
  if (pressed || ms - lastFrame >= ui.frameMs()) {
    lastFrame = ms;
    drawFrame();
  }
  delay(2);
}
#endif
