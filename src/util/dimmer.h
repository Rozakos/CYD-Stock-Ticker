#pragma once

// Idle dimming and the touch that wakes the screen. No Arduino dependencies.

#include <stdint.h>

namespace util {

class Dimmer {
 public:
  // Call on every touch read. Returns true if the touch may reach the UI.
  // The touch that wakes a dimmed screen never does, up to its release.
  bool update(bool touched, uint32_t now, uint32_t after_ms) {
    if (touched) {
      last_touch_ = now;
      released_   = false;
      if (dimmed_) { dimmed_ = false; swallow_ = true; }
      return !swallow_;
    }
    // The resistive panel drops out briefly under a light finger; only a
    // release that lasts ends the swallowed touch.
    if (swallow_) {
      if (!released_) { released_ = true; released_at_ = now; }
      else if (now - released_at_ >= kReleaseMs) swallow_ = false;
    }
    if (after_ms == 0) dimmed_ = false;
    else if (now - last_touch_ >= after_ms) dimmed_ = true;
    return false;
  }
  bool dimmed() const { return dimmed_; }

  static constexpr uint32_t kReleaseMs = 80;

 private:
  uint32_t last_touch_  = 0;
  uint32_t released_at_ = 0;
  bool     dimmed_      = false;
  bool     swallow_     = false;
  bool     released_    = false;
};

}  // namespace util
