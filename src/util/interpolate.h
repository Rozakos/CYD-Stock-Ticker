#pragma once

#include <stddef.h>

namespace util {

// Most points a curve can go through (cfg::HISTORY_POINTS).
inline constexpr size_t MAX_CURVE_POINTS = 60;

// Smooth curve through the `n` points (x[i], y[i]), read off at `out_n` evenly
// spaced places from the first to the last point. `x` must increase; nullptr
// means evenly spaced points.
//
// Monotone cubic (Fritsch-Carlson): between two points the curve never goes
// above the higher or below the lower one, so it invents no highs and lows.
// Not re-entrant (static buffer): the UI task only.
void smooth_curve(const float* x, const float* y, size_t n, float* out, size_t out_n);

}  // namespace util
