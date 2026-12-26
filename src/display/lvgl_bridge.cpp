#include "lvgl_bridge.h"

#include <Arduino.h>
#include <lvgl.h>

#include "lgfx_cyd.hpp"
#include "../config.h"
#include "../util/dimmer.h"

namespace {

LGFX_CYD* g_gfx = nullptr;

util::Dimmer g_dimmer;
uint32_t     g_dimAfterMs = 0;
uint8_t      g_dimBright  = 25;
uint8_t      g_brightness = 255;

// One buffer of 16 lines, two bytes per pixel. A second one only helps when the
// flush runs in the background (DMA); flush_cb waits for the panel. Count bytes,
// not lv_color_t: that is 3 bytes in LVGL 9 whatever LV_COLOR_DEPTH says.
constexpr uint32_t LINES = 16;
alignas(LV_DRAW_BUF_ALIGN) uint8_t g_buf[cfg::SCREEN_W * LINES * 2];

void flush_cb(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
  const int32_t w = area->x2 - area->x1 + 1;
  const int32_t h = area->y2 - area->y1 + 1;
  g_gfx->startWrite();
  g_gfx->setAddrWindow(area->x1, area->y1, w, h);
  g_gfx->writePixels(reinterpret_cast<uint16_t*>(px), w * h, true);
  g_gfx->endWrite();
  lv_display_flush_ready(disp);
}

void touch_cb(lv_indev_t*, lv_indev_data_t* data) {
  uint16_t x = 0, y = 0;
  const bool touched = g_gfx->getTouch(&x, &y);
  const bool pass = g_dimmer.update(touched, millis(), g_dimAfterMs);
  const uint8_t want = g_dimmer.dimmed() ? g_dimBright : 255;
  if (want != g_brightness) {
    g_brightness = want;
    g_gfx->setBrightness(want);
  }
  if (pass) {
    data->state = LV_INDEV_STATE_PRESSED;
    data->point.x = x;
    data->point.y = y;
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

uint32_t tick_cb(void) { return millis(); }

}  // namespace

namespace bridge {

void init(LGFX_CYD* gfx) {
  g_gfx = gfx;
  lv_tick_set_cb(tick_cb);

  lv_display_t* disp = lv_display_create(cfg::SCREEN_W, cfg::SCREEN_H);
  lv_display_set_flush_cb(disp, flush_cb);
  lv_display_set_buffers(disp, g_buf, nullptr, sizeof(g_buf),
                         LV_DISPLAY_RENDER_MODE_PARTIAL);

  lv_indev_t* touch = lv_indev_create();
  lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(touch, touch_cb);
}

void setDimming(uint32_t after_s, int level_pct) {
  g_dimAfterMs = after_s * 1000UL;
  g_dimBright  = (uint8_t)(255 * (level_pct < 0 ? 0 : level_pct > 100 ? 100 : level_pct) / 100);
}

}  // namespace bridge
