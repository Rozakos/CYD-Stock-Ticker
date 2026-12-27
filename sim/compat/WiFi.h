#pragma once
// Pretend we're connected to a known network, unless a test says otherwise.

#include "Arduino.h"

#define WL_CONNECTED 3

struct IPAddress {
  String toString() const { return String("192.168.1.50"); }
};

class WiFiStub {
 public:
  int           status()   const { return online ? WL_CONNECTED : 6; }
  long          RSSI()     const { return -55; }
  String        SSID()     const { return String("SimNet"); }
  IPAddress     localIP()  const { return {}; }
  int           hostByName(const char*, IPAddress&) const { return dns; }

  bool online = true;
  bool dns    = true;
};

extern WiFiStub WiFi;
