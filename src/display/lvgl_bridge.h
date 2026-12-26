#pragma once

#include <stdint.h>

class LGFX_CYD;

namespace bridge {

void init(LGFX_CYD* gfx);
// Dim the backlight to level_pct after after_s without a touch (0 = never).
// The touch that wakes it does nothing else. UI task only.
void setDimming(uint32_t after_s, int level_pct);

}  // namespace bridge
