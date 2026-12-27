#pragma once

// Boot picture: the logo on white, unpacked from flash run by run. Needs no
// heap. hline(x, y, width, rgb565) draws one run.

#include <stdint.h>

#include "brand_data.h"

namespace splash {

template <typename HLine>
void draw(int screen_w, int screen_h, HLine hline) {
  const int x0 = (screen_w - brand::SPLASH_W) / 2;
  int x = 0;
  int y = (screen_h - brand::SPLASH_H) / 2;
  for (size_t i = 0; i + 2 < brand::SPLASH_RLE_LEN; i += 3) {
    const int n = brand::SPLASH_RLE[i];
    hline(x0 + x, y, n, (uint16_t)(brand::SPLASH_RLE[i + 1] | brand::SPLASH_RLE[i + 2] << 8));
    x += n;
    if (x >= brand::SPLASH_W) { x = 0; ++y; }
  }
}

}  // namespace splash
