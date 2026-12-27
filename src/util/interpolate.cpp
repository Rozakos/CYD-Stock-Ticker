#include "interpolate.h"

#include <math.h>

namespace util {

void smooth_curve(const float* x, const float* y, size_t n, float* out, size_t out_n) {
  static float slope[MAX_CURVE_POINTS];
  if (n > MAX_CURVE_POINTS) n = MAX_CURVE_POINTS;
  if (n == 0 || out_n == 0) return;
  if (n == 1 || out_n == 1) {
    for (size_t k = 0; k < out_n; ++k) out[k] = y[0];
    return;
  }
  auto at     = [&](size_t i) { return x ? x[i] : (float)i; };
  auto secant = [&](size_t i) { return (y[i + 1] - y[i]) / (at(i + 1) - at(i)); };

  // The slope at a point is the mean of both sides, and zero at a high or low.
  slope[0]     = secant(0);
  slope[n - 1] = secant(n - 2);
  for (size_t i = 1; i + 1 < n; ++i) {
    const float a = secant(i - 1), b = secant(i);
    slope[i] = a * b > 0 ? (a + b) / 2 : 0;
  }
  // Limit both slopes of each piece so that the cubic stays monotone.
  for (size_t i = 0; i + 1 < n; ++i) {
    const float d = secant(i);
    if (d == 0) {
      slope[i] = slope[i + 1] = 0;
      continue;
    }
    const float a = slope[i] / d, b = slope[i + 1] / d;
    const float s = a * a + b * b;
    if (s > 9) {
      slope[i]     = 3 / sqrtf(s) * a * d;
      slope[i + 1] = 3 / sqrtf(s) * b * d;
    }
  }

  const float from = at(0), to = at(n - 1);
  size_t i = 0;
  for (size_t k = 0; k < out_n; ++k) {
    const float px = from + (to - from) * k / (out_n - 1);
    while (i + 2 < n && px >= at(i + 1)) ++i;
    const float h  = at(i + 1) - at(i);
    const float t  = (px - at(i)) / h;
    const float t2 = t * t, t3 = t2 * t;
    out[k] = (2 * t3 - 3 * t2 + 1) * y[i] + (t3 - 2 * t2 + t) * h * slope[i] +
             (3 * t2 - 2 * t3) * y[i + 1] + (t3 - t2) * h * slope[i + 1];
  }
}

}  // namespace util
