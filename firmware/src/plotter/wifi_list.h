#pragma once
// The Wi-Fi networks the device knows, newest first, and the checks on what the setup page sends.
// No radio here: the device (wifi_setup.cpp, data_sync.cpp) and the tests share it.
#include <stdint.h>
#include <string.h>
#include <stdio.h>

namespace mui {

constexpr int WIFI_MAX = 5;
#pragma pack(push, 1)
struct WifiNet { char ssid[33], pass[65]; };
struct WifiList {
  uint32_t magic = 0x31494657u;  // "WFI1"
  uint8_t n = 0;
  WifiNet net[WIFI_MAX] = {};

  bool good() const {
    if (magic != 0x31494657u || n > WIFI_MAX) return false;
    for (int i = 0; i < n; i++) if (!net[i].ssid[0] || !memchr(net[i].ssid, 0, sizeof net[i].ssid) || !memchr(net[i].pass, 0, sizeof net[i].pass)) return false;
    return true;
  }
  int find(const char* ssid) const { for (int i = 0; i < n; i++) if (!strcmp(net[i].ssid, ssid)) return i; return -1; }
  void remove(int i) {
    if (i < 0 || i >= n) return;
    memmove(net + i, net + i + 1, (n - i - 1) * sizeof net[0]);
    n--;
    memset(net + n, 0, sizeof net[0]);
  }
  // Puts it first. A known name gets the new password; when full, the oldest one goes.
  // False: not a name or password that Wi-Fi allows (empty password = open network).
  bool add(const char* ssid, const char* pass) {
    const size_t s = strlen(ssid), p = strlen(pass);
    if (!s || s > 32 || p > 64 || (p && p < 8)) return false;
    WifiNet w = {};
    memcpy(w.ssid, ssid, s); memcpy(w.pass, pass, p);
    remove(find(w.ssid));
    if (n == WIFI_MAX) n--;
    memmove(net + 1, net, n * sizeof net[0]);
    net[0] = w;
    n++;
    return true;
  }
  // The order to try them in: those heard now from strong to weak, then the rest (they may hide their name).
  // rssi[i] belongs to net[i]; 0 = not heard.
  int order(const int* rssi, uint8_t* out) const {
    for (int i = 0; i < n; i++) out[i] = (uint8_t)i;
    for (int i = 1; i < n; i++)
      for (int k = i; k > 0; k--) {
        const int a = rssi[out[k]], b = rssi[out[k - 1]];
        if (!(a && (!b || a > b))) break;
        const uint8_t t = out[k]; out[k] = out[k - 1]; out[k - 1] = t;
      }
    return n;
  }
};
#pragma pack(pop)

// Turns what a person types ("matsya-ai.onrender.com", "https://site/", a full address) into the address
// of the data. https unless http:// was typed. False when it cannot be one or does not fit.
inline bool serverUrl(const char* in, char* out, size_t size) {
  static const char kPath[] = "/api/v1/marine_bundle";
  while (*in == ' ') in++;
  const char* scheme = "https://";
  if (!strncmp(in, "https://", 8)) in += 8;
  else if (!strncmp(in, "http://", 7)) { in += 7; scheme = "http://"; }
  size_t n = strlen(in);
  while (n && (in[n - 1] == ' ' || in[n - 1] == '/')) n--;
  size_t host = 0, colon = 0;
  bool dot = false;
  while (host < n && in[host] != '/') { if (in[host] == '.') dot = true; if (in[host] == ':' && !colon) colon = host; host++; }
  if (host < 3 || !dot || in[0] == '.' || in[0] == '-' || colon == 1) return false;  // a name with a dot, or an IP address
  for (size_t i = 0; i < n; i++) {
    const char c = in[i];
    const bool digit = c >= '0' && c <= '9';
    const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || digit || c == '-' || c == '.';
    if (colon && i > colon && i < host && !digit) return false;  // only a port after the colon
    if (!word && !(i == colon && colon) && !(i >= host && (c == '/' || c == '_'))) return false;  // also stops user:pass@host and ?query
  }
  const size_t keep = host == n ? host : strstr(in, kPath) ? n : host;  // any other page of the site: use the site
  const int w = snprintf(out, size, "%s%.*s%s", scheme, (int)keep, in, keep == host ? kPath : "");
  return w > 0 && (size_t)w < size;
}

struct WifiSetup {  // what the setup screen shows
  bool active = false;
  char ap[24] = "", pass[12] = "", saved[33] = "";
  uint8_t known = 0;
};

}  // namespace mui
