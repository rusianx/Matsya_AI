#include "wifi_setup.h"
#if !defined(MATSYA_SIM) && defined(ARDUINO)
#include <Arduino.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <new>

namespace mui {
namespace {
WifiList list;
WifiSetup state;
WebServer* web = nullptr;
DNSServer* dns = nullptr;
char address[96];
bool changed = false;
uint32_t lastUse = 0;
constexpr uint32_t IDLE_MS = 10 * 60000UL;  // forgotten: the radio goes off again

void store() {
  Preferences p;
  if (p.begin("matsya_wifi", false)) { p.putBytes("list", &list, sizeof list); p.end(); }
  state.known = list.n;
}
String esc(const char* s) {
  String o;
  for (; *s; s++) {
    if (*s == '&') o += "&amp;"; else if (*s == '<') o += "&lt;"; else if (*s == '>') o += "&gt;";
    else if (*s == '"') o += "&quot;"; else if (*s == '\'') o += "&#39;"; else o += *s;
  }
  return o;
}
void page(const char* note = "") {
  lastUse = millis();
  String h;
  h.reserve(5200);
  h = F("<!doctype html><html lang=en><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><title>Matsya Wi-Fi</title>"
        "<style>body{font:17px sans-serif;max-width:440px;margin:0 auto;padding:16px;color:#0b2a44}input,button{font:inherit;width:100%;box-sizing:border-box;padding:12px;margin:4px 0 12px;border:1px solid #789;border-radius:8px}"
        "button{background:#0b5cad;color:#fff;border:0}.s{background:#fff;color:#a11;border:1px solid #a11;width:auto;padding:6px 12px;margin:0}li{margin:8px 0}b.n{display:block;background:#e3f3e6;padding:12px;border-radius:8px}</style><h2>Matsya Wi-Fi</h2>");
  if (*note) { h += "<b class=n>"; h += esc(note); h += "</b>"; }
  h += F("<h3>Add a network</h3><form method=post action=/add><label>Name<input name=s list=l maxlength=32 required autocapitalize=off autocorrect=off></label><datalist id=l>");
  const int n = WiFi.scanComplete();
  for (int i = 0; i < n && i < 20; i++) { h += "<option value=\""; h += esc(WiFi.SSID(i).c_str()); h += "\">"; }
  h += F("</datalist><label>Password (empty for an open network)<input name=p type=password maxlength=64 autocomplete=off></label><button>Save network</button></form>"
         "<p>2.4 GHz only. Networks that open a login page in the browser do not work; use a phone hotspot there.</p><h3>Saved networks</h3><ul>");
  for (int i = 0; i < list.n; i++) {
    h += "<li><form method=post action=/del>"; h += esc(list.net[i].ssid);
    h += " <input type=hidden name=s value=\""; h += esc(list.net[i].ssid); h += "\"><button class=s>Forget</button></form>";
  }
  if (!list.n) h += "<li>None yet";
  h += F("</ul><h3>Server</h3><form method=post action=/url><label>Website address<input name=u maxlength=90 required autocapitalize=off value=\"");
  h += esc(address);
  h += F("\"></label><button>Save address</button></form><p>When finished, press Back on the device, then Sync.</p></html>");
  web->sendHeader("Cache-Control", "no-store");
  web->send(200, "text/html; charset=utf-8", h);
}
}  // namespace

const WifiList& wifiKnown() { return list; }
const WifiSetup& wifiSetupState() { return state; }
void wifiUse(const char* ssid, const char* pass) { if (list.add(ssid, pass)) store(); }
void wifiLoad(const MarineSettings& cfg) {
  Preferences p;
  WifiList* in = new (std::nothrow) WifiList;
  if (in && p.begin("matsya_wifi", true)) {
    if (p.getBytesLength("list") == sizeof *in && p.getBytes("list", in, sizeof *in) == sizeof *in && in->good()) { list = *in; state.known = list.n; delete in; p.end(); return; }
    p.end();
  }
  delete in;
  if (cfg.wifiSsid[0]) wifiUse(cfg.wifiSsid, cfg.wifiPass);
}

bool wifiSetupStart(const char* url) {
  if (state.active) return true;
  strlcpy(address, url, sizeof address);
  snprintf(state.ap, sizeof state.ap, "Matsya-%04X", (unsigned)(ESP.getEfuseMac() >> 32 & 0xFFFF));
  snprintf(state.pass, sizeof state.pass, "%08u", (unsigned)(esp_random() % 100000000u));
  state.saved[0] = 0;
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);  // the station side only looks for names
  if (!WiFi.softAP(state.ap, state.pass, 1, 0, 2)) { WiFi.mode(WIFI_OFF); return false; }
  web = new (std::nothrow) WebServer(80);
  dns = new (std::nothrow) DNSServer;
  state.active = true;
  if (!web || !dns) { wifiSetupStop(); return false; }
  dns->start(53, "*", WiFi.softAPIP());  // phones then offer the page by themselves
  web->on("/", HTTP_GET, [] { page(); });
  web->on("/add", HTTP_POST, [] {
    const String s = web->arg("s"), p = web->arg("p");
    if (!list.add(s.c_str(), p.c_str())) { page("Not saved: the password must have 8 to 64 characters."); return; }
    store();
    strlcpy(state.saved, s.c_str(), sizeof state.saved);
    changed = true;
    page("Saved. Add another, or press Back on the device and then Sync.");
  });
  web->on("/del", HTTP_POST, [] { list.remove(list.find(web->arg("s").c_str())); store(); changed = true; page("Forgotten."); });
  web->on("/url", HTTP_POST, [] {
    char u[sizeof address];
    if (!serverUrl(web->arg("u").c_str(), u, sizeof u)) { page("That is not a website address."); return; }
    strlcpy(address, u, sizeof address);
    changed = true;
    page("Server address saved.");
  });
  web->onNotFound([] { web->sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/"); web->send(302, "text/plain", ""); });
  web->begin();
  WiFi.scanNetworks(true);  // in the background; the page lists what it found
  lastUse = millis();
  Serial.printf("[WiFi] setup network %s started (WPA2), heap %u\n", state.ap, (unsigned)ESP.getFreeHeap());
  return true;
}
void wifiSetupStop() {
  if (!state.active) return;
  if (web) { web->stop(); delete web; web = nullptr; }
  if (dns) { dns->stop(); delete dns; dns = nullptr; }
  WiFi.scanDelete();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  state.active = false;
  state.pass[0] = 0;
  Serial.println("[WiFi] setup network closed, radio off");
}
bool wifiSetupLoop(WifiNet& first, char* url, size_t urlSize) {
  if (!state.active) return false;
  dns->processNextRequest();
  web->handleClient();
  if (millis() - lastUse > IDLE_MS) { wifiSetupStop(); return false; }
  if (!changed) return false;
  changed = false;
  memset(&first, 0, sizeof first);
  if (list.n) first = list.net[0];
  strlcpy(url, address, urlSize);
  return true;
}
}  // namespace mui
#endif
