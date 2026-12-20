#pragma once
// Replacing a file in flash so that a power cut, a full disk or a bad write never costs the old one:
// write "<name>.new", read it back, then rename over the old file (LittleFS renames atomically).
// FS is LittleFS on the device and a fake that fails on demand in the tests.
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string>

namespace mui {

enum StoreResult : uint8_t { STORE_OK, STORE_FULL, STORE_FAILED };
constexpr size_t STORE_SPARE = 8192;  // LittleFS needs free blocks for its own records

template <class FS> StoreResult storeWrite(FS& fs, const char* path, const void* data, size_t n) {
  const std::string tmp = std::string(path) + ".new";
  if (fs.exists(tmp.c_str())) fs.remove(tmp.c_str());  // left over from a power cut
  if (fs.usedBytes() + n + STORE_SPARE > fs.totalBytes()) return STORE_FULL;
  bool ok = false;
  {
    auto f = fs.open(tmp.c_str(), "w");
    if (f) ok = f.write((const uint8_t*)data, n) == n;
    f.close();
  }
  if (ok) {  // what is in flash must be what was written
    auto f = fs.open(tmp.c_str(), "r");
    ok = f && f.size() == n;
    uint8_t b[128];
    for (size_t at = 0; ok && at < n;) {
      const size_t k = n - at < sizeof b ? n - at : sizeof b;
      ok = f.read(b, k) == (decltype(f.read(b, k)))k && memcmp(b, (const uint8_t*)data + at, k) == 0;
      at += k;
    }
    f.close();
  }
  if (ok && fs.rename(tmp.c_str(), path)) return STORE_OK;
  fs.remove(tmp.c_str());
  return STORE_FAILED;
}

}  // namespace mui
