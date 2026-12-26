#pragma once
#include <lvgl.h>
#include <stdint.h>

namespace util {

// x offset of point `i` when `slots` points are spread evenly over `width` px.
inline int32_t slot_x(int i, int32_t width, int slots) {
  return width * i / (slots - 1);
}

// Scanline polygon-fill rasterizer used by the detail chart and the list
// sparklines. Draws a vertical gradient (color at top, transparent at
// bottom) clipped to the polygon whose top edge is the curve
// (slot_x(i, width, slots), ys[i]) for i in [0, n), n <= slots, and whose
// bottom edge is a horizontal line at y = bottom_y. ys are local to the curve's
// box; (ox, oy) is its absolute top-left.
//
// top_opa is the alpha at row 0 (top). Each row's alpha is interpolated
// linearly to 0 at bottom_y. The polygon is rasterised as one horizontal
// lv_draw_rect per output row — every pixel in a given row uses the SAME
// alpha, so vertical bands cannot appear at trapezoid seams (which was
// the symptom of every previous per-x-column or per-trapezoid attempt).
//
// Only rows inside the layer's clip area are queued. LVGL draws the screen in
// strips and would otherwise allocate every row of the curve again per strip.
void draw_polyline_fill(lv_layer_t* layer, const int16_t* ys, int n,
                        int32_t width, int slots, int32_t ox, int32_t oy,
                        int32_t bottom_y, lv_color_t color, lv_opa_t top_opa);

}  // namespace util
