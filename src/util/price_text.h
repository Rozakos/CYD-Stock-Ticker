#pragma once

#include <math.h>
#include <stddef.h>
#include <stdio.h>

#include <initializer_list>

namespace util {

// "1234.5" with two decimals gives "1,234.50".
inline void format_number(char* out, size_t size, float v, int decimals) {
  char digits[24];
  const int n     = snprintf(digits, sizeof(digits), "%.*f", decimals, v);
  const int whole = decimals ? n - decimals - 1 : n;   // digits before the point
  const int first = digits[0] == '-' ? 1 : 0;
  size_t at = 0;
  for (int i = 0; i < n && at + 2 < size; ++i) {
    if (i > first && i < whole && (whole - i) % 3 == 0) out[at++] = ',';
    out[at++] = digits[i];
  }
  out[at] = '\0';
}

// Cents for shares, more digits for coins worth less than a dollar.
inline int price_decimals(float v) {
  return v >= 1.0f || v == 0.0f ? 2 : v >= 0.01f ? 4 : v >= 0.0001f ? 6 : 8;
}

// "193.20", "1,234.56", "742,100", "0.0342". `out` needs 16 bytes.
inline void format_price(char* out, size_t size, float v) {
  format_number(out, size, v, v >= 100000.0f ? 0 : price_decimals(v));
}

// Distance between the grid lines of a chart.
struct AxisStep {
  float size;
  int   decimals;   // its labels need
};

// 1, 2, 2.5 or 5 times a power of ten, at most five of them over `range`.
inline AxisStep axis_step(float range) {
  const int   power = (int)floorf(log10f(range / 5));
  const float unit  = powf(10.0f, power);
  for (const float m : {1.0f, 2.0f, 2.5f, 5.0f}) {
    if (m == 2.5f && power < 1) continue;   // its labels would need one more digit
    if (range <= 5.001f * m * unit) return {m * unit, power < 0 ? -power : 0};
  }
  return {10 * unit, power < -1 ? -power - 1 : 0};
}

}  // namespace util
