#pragma once

#include <stdint.h>

// Battery sense on GPIO35 (P3 connector) through a 100k/100k divider.
// Wiring: docs/battery-sense.md. Off by default.
namespace battery {

constexpr int kPin = 35;

struct State {
  bool valid;    // false: "no reading"
  bool low;
  int  percent;  // rough estimate
  int  mv;       // calibrated
};

// UI task only. Samples at most every 2 s; does nothing when not enabled.
void poll(bool enabled, uint32_t now_ms);
// Smoothed, uncalibrated battery voltage; 0 = no reading. Any task.
int   raw_mv();
State state(int cal_permil);

}  // namespace battery
