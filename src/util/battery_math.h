#pragma once

// Li-ion battery numbers. No Arduino dependencies: unit-tested on the host.

#include <math.h>
#include <stddef.h>

namespace batt {

constexpr int kDividerRatio = 2;       // 100k over 100k
constexpr int kMinMv        = 2500;    // below: wire off or no cell
constexpr int kMaxMv        = 4350;    // above: not a single Li-ion cell
constexpr int kMaxSpreadMv  = 150;     // at the pin, within one burst
constexpr int kLowPercent   = 15;
constexpr int kCalMin       = 850;     // permil
constexpr int kCalMax       = 1150;

// Calibrated battery voltage, or 0 when the value is impossible.
inline int battery_mv(int raw_mv, int cal_permil) {
  const int mv = (int)((long)raw_mv * cal_permil / 1000);
  return (mv >= kMinMv && mv <= kMaxMv) ? mv : 0;
}

// Rough charge left, in steps of 5. A voltage curve of a lightly loaded cell:
// an estimate, never an exact figure.
inline int percent(int mv) {
  struct Point { int mv, pct; };
  static const Point curve[] = {{3300, 0},  {3500, 5},  {3600, 10}, {3700, 20},
                                {3750, 30}, {3790, 40}, {3830, 50}, {3870, 60},
                                {3920, 70}, {3980, 80}, {4060, 90}, {4150, 100}};
  constexpr size_t n = sizeof(curve) / sizeof(curve[0]);
  if (mv <= curve[0].mv) return 0;
  for (size_t i = 1; i < n; ++i) {
    if (mv >= curve[i].mv) continue;
    const Point a = curve[i - 1], b = curve[i];
    const int pct = a.pct + (b.pct - a.pct) * (mv - a.mv) / (b.mv - a.mv);
    return (pct + 2) / 5 * 5;
  }
  return 100;
}

// One-point calibration: factor that turns `raw_mv` into the measured voltage.
inline bool calibration(float measured_v, int raw_mv, int& permil) {
  if (raw_mv <= 0 || !(measured_v >= 2.5f && measured_v <= 4.35f)) return false;
  const int p = (int)lroundf(measured_v * 1000.0f * 1000.0f / (float)raw_mv);
  if (p < kCalMin || p > kCalMax) return false;
  permil = p;
  return true;
}

}  // namespace batt
