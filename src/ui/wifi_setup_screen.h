#pragma once

#include <Arduino.h>

// How to connect the ticker to a network: shown while its own access point is up.
namespace wifi_setup_screen {

// An empty password means an open access point.
void show(const String& ap_ssid, const String& ap_pass);
void tick();   // every UI poll: the state of the connection

}  // namespace wifi_setup_screen
