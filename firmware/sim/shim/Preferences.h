#pragma once
// Stand-in for the ESP32 Preferences library: the same calls, kept in memory.
#include <stdint.h>
#include <string.h>
#include <map>
#include <string>
typedef std::map<std::string, std::string> SimStore;
extern SimStore gSimStore;  // survives a simulated power cut

class Preferences {
 public:
  bool begin(const char* ns, bool) { ns_ = std::string(ns) + "/"; return true; }
  void end() {}
  size_t putBytes(const char* k, const void* p, size_t n) { gSimStore[ns_ + k].assign((const char*)p, n); return n; }
  size_t getBytesLength(const char* k) { SimStore::iterator i = gSimStore.find(ns_ + k); return i == gSimStore.end() ? 0 : i->second.size(); }
  size_t getBytes(const char* k, void* p, size_t n) { const size_t m = getBytesLength(k); if (!m || m > n) return 0; memcpy(p, gSimStore[ns_ + k].data(), m); return m; }
#define SIM_PREF(Name, T) \
  size_t put##Name(const char* k, T v) { return putBytes(k, &v, sizeof v); } \
  T get##Name(const char* k, T d) { T v; return getBytes(k, &v, sizeof v) == sizeof v ? v : d; }
  SIM_PREF(Bool, bool)
  SIM_PREF(Double, double)
  SIM_PREF(Float, float)
  SIM_PREF(UChar, uint8_t)
  SIM_PREF(Char, int8_t)
  SIM_PREF(UShort, uint16_t)
#undef SIM_PREF

 private:
  std::string ns_;
};
