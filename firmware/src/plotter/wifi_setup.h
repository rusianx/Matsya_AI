#pragma once
// Wi-Fi setup from a phone: the device opens its own network, protected by a password that is new each
// time and only shown on its screen, with one page to add networks and to set the server address.
#include "../settings_store.h"
#include "wifi_list.h"

namespace mui {
void wifiLoad(const MarineSettings& cfg);       // at start; also takes over the network of the firmware
void wifiUse(const char* ssid, const char* pass);  // one that came with a new firmware
const WifiList& wifiKnown();
bool wifiSetupStart(const char* currentUrl);
void wifiSetupStop();
const WifiSetup& wifiSetupState();
// Serves the page. True when something was saved: then `first` and `url` are the new values.
bool wifiSetupLoop(WifiNet& first, char* url, size_t urlSize);
}  // namespace mui
