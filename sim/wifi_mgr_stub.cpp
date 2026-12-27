// Sim stub for wifi_mgr — the device build uses the real one in
// src/net/wifi_mgr.cpp (depends on Arduino-ESP32 WiFi.h, which we don't
// have on host). The setup screen only reads the connection state, which a test
// can set through sim_wifi.

#include "Arduino.h"
#include "../src/net/wifi_mgr.h"

namespace sim_wifi {
wifi_mgr::StaStatus status = wifi_mgr::StaStatus::Idle;
}

namespace wifi_mgr {

void begin(SettingsStore&) {}
void retrySta(SettingsStore&) {}
bool connect(const String&, const String&) { return false; }
void startApFallback() {}

bool   connected() { return false; }
bool   apActive()  { return true; }
StaStatus   staStatus()      { return sim_wifi::status; }
const char* lastFailMessage() { return "Wrong password"; }
String ip()        { return String("192.168.4.1"); }
String apSsid()    { return String("CYD-Setup-AB12"); }
String apPass()    { return String(); }  // open AP

}  // namespace wifi_mgr
