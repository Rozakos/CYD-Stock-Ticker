#include "area_fill.h"

namespace util {

void draw_polyline_fill(lv_layer_t* layer, const int16_t* ys, int n,
                        int32_t width, int slots, int32_t ox, int32_t oy,
                        int32_t bottom_y, lv_color_t color, lv_opa_t top_opa) {
  if (!layer || !ys || n < 2 || slots < n || bottom_y <= 0) return;

  int32_t y_from = layer->_clip_area.y1 - oy;
  int32_t y_to   = layer->_clip_area.y2 - oy + 1;
  if (y_from < 0)      y_from = 0;
  if (y_to > bottom_y) y_to = bottom_y;
  if (y_from >= y_to) return;

  lv_draw_rect_dsc_t row_dsc;
  lv_draw_rect_dsc_init(&row_dsc);
  row_dsc.bg_color            = color;
  row_dsc.border_width        = 0;
  row_dsc.bg_grad.dir         = LV_GRAD_DIR_NONE;
  row_dsc.bg_grad.stops_count = 0;

  // The curve is monotone between two samples, so a row crosses it at most once
  // per sample pair (HISTORY_POINTS - 1), not once per drawn segment.
  static constexpr int MAX_CROSSINGS = 64;
  int16_t crossings[MAX_CROSSINGS];

  for (int32_t y = y_from; y < y_to; ++y) {
    const int alpha = ((int)top_opa * (bottom_y - y)) / bottom_y;
    if (alpha <= 0) break;   // it only gets fainter further down
    row_dsc.bg_opa = (lv_opa_t)alpha;

    // Half-open bracketing so each crossing is counted exactly once. The points
    // run left to right, so the crossings come out sorted.
    int n_cross = 0;
    for (int i = 0; i + 1 < n && n_cross < MAX_CROSSINGS; ++i) {
      const int32_t y0 = ys[i];
      const int32_t y1 = ys[i + 1];
      if ((y0 < y) == (y1 < y)) continue;
      const int32_t x0 = slot_x(i, width, slots);
      const int32_t x1 = slot_x(i + 1, width, slots);
      crossings[n_cross++] = (int16_t)(x0 + ((x1 - x0) * (y - y0)) / (y1 - y0));
    }

    auto span = [&](int32_t from, int32_t to) {
      const lv_area_t r = {ox + from, oy + y, ox + to, oy + y};
      lv_draw_rect(layer, &row_dsc, &r);
    };
    bool in = ys[0] < y;
    int32_t x_curr = 0;
    for (int k = 0; k < n_cross; ++k) {
      if (in && crossings[k] > x_curr) span(x_curr, crossings[k] - 1);
      x_curr = crossings[k];
      in = !in;
    }
    const int32_t x_end = slot_x(n - 1, width, slots);
    if (in && x_end > x_curr) span(x_curr, x_end);
  }
}

}  // namespace util
