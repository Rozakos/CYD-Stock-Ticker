#include "battery.h"

#include <Arduino.h>

#include <atomic>

#ifndef SIM_BUILD
#include <driver/adc.h>
#endif

#include "../util/battery_math.h"

namespace battery {
namespace {

std::atomic<int> g_raw{0};

constexpr int      kSamples  = 16;
constexpr uint32_t kPeriodMs = 2000;

}  // namespace

void poll(bool enabled, uint32_t now_ms) {
  static bool     started = false;
  static uint32_t last    = 0;
  if (!enabled) {
    g_raw = 0;
    started = false;
    return;
  }
  if (started && now_ms - last < kPeriodMs) return;
  if (!started) {
#ifndef SIM_BUILD
    // Keep the ADC powered. Switching it on glitches GPIO36/39 (ESP32
    // erratum), which are the touch controller's IRQ and data lines.
    adc_power_acquire();
#endif
    analogSetPinAttenuation(kPin, ADC_11db);   // about 0.15-2.45 V
  }
  started = true;
  last    = now_ms;

  long sum = 0;
  int  lo = 100000, hi = 0;
  for (int i = 0; i < kSamples; ++i) {
    const int mv = (int)analogReadMilliVolts(kPin);   // eFuse-calibrated
    sum += mv;
    if (mv < lo) lo = mv;
    if (mv > hi) hi = mv;
  }
  const int raw = (int)(sum / kSamples) * batt::kDividerRatio;
  // A floating pin is noisy or sits far outside a cell's range.
  if (hi - lo > batt::kMaxSpreadMv || raw < batt::kMinMv * 9 / 10 ||
      raw > batt::kMaxMv * 11 / 10) {
    g_raw = 0;
    return;
  }
  const int old = g_raw;
  // Smooth over about 15 s, but follow a real jump (charger, new cell) at once.
  g_raw = (old == 0 || abs(raw - old) > 200) ? raw : old + (raw - old) / 8;
}

int raw_mv() { return g_raw; }

State state(int cal_permil) {
  State s{};
  s.mv = batt::battery_mv(raw_mv(), cal_permil);
  s.valid = s.mv > 0;
  if (s.valid) {
    s.percent = batt::percent(s.mv);
    s.low     = s.percent <= batt::kLowPercent;
  }
  return s;
}

}  // namespace battery
