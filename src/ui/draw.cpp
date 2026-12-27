#include "draw.h"

#include <algorithm>

#include "../net/icon_store.h"
#include "../util/fnv.h"

namespace draw {

namespace {

// 13 x 13 px, one opacity per pixel.
constexpr uint8_t STAR[13 * 13] = {
    0, 0, 0, 0, 0, 0, 32, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 8, 207, 8, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 88, 255, 88, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 199, 255, 199, 0, 0, 0, 0, 0,
    16, 60, 72, 96, 128, 255, 255, 255, 128, 96, 72, 60, 16,
    24, 195, 255, 255, 255, 255, 255, 255, 255, 255, 255, 195, 24,
    0, 8, 167, 255, 255, 255, 255, 255, 255, 255, 167, 8, 0,
    0, 0, 0, 143, 255, 255, 255, 255, 255, 143, 0, 0, 0,
    0, 0, 0, 108, 255, 255, 255, 255, 255, 108, 0, 0, 0,
    0, 0, 0, 167, 255, 255, 223, 255, 255, 167, 0, 0, 0,
    0, 0, 0, 231, 227, 88, 0, 88, 227, 231, 0, 0, 0,
    0, 0, 28, 143, 16, 0, 0, 0, 16, 143, 28, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
const lv_image_dsc_t kStar = [] {
  lv_image_dsc_t d = {};
  d.header.magic  = LV_IMAGE_HEADER_MAGIC;
  d.header.cf     = LV_COLOR_FORMAT_A8;
  d.header.w      = 13;
  d.header.h      = 13;
  d.header.stride = 13;
  d.data_size     = sizeof(STAR);
  d.data          = STAR;
  return d;
}();

// Discs behind the letters, all bright enough for dark text.
constexpr uint32_t DISCS[] = {0x60a5fa, 0xa78bfa, 0xf472b6, 0xfb923c, 0x34d399,
                              0xfbbf24, 0x22d3ee, 0xf87171, 0xa3e635, 0x818cf8};

lv_point_t origin(lv_obj_t* obj) {
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  return {a.x1, a.y1 - lv_obj_get_scroll_y(obj)};
}

int curve_x(const Curve& v, int i) { return v.w * i / (v.n - 1); }

// The area below the line, as one box per row of pixels between its crossings
// with the line. One opacity per row: slices in the other direction show seams.
void fill_below(const Canvas& c, int x, int y, const Curve& v) {
  const int from = std::max<int>(0, c.layer->_clip_area.y1 - c.y - y);
  const int to   = std::min<int>(v.h, c.layer->_clip_area.y2 - c.y - y + 1);
  for (int row = from; row < to; ++row) {
    const lv_opa_t opa = v.fill * (v.h - row) / v.h;
    int  start  = 0;
    bool inside = v.y[0] < row;
    for (int i = 0; i + 1 < v.n; ++i) {
      const int y0 = v.y[i], y1 = v.y[i + 1];
      if ((y0 < row) == (y1 < row)) continue;
      const int x0 = curve_x(v, i);
      const int cross = x0 + (curve_x(v, i + 1) - x0) * (row - y0) / (y1 - y0);
      if (inside) box(c, x + start, y + row, cross - start, 1, v.color, 0, opa);
      start  = cross;
      inside = !inside;
    }
    if (inside) box(c, x + start, y + row, v.w - start + 1, 1, v.color, 0, opa);
  }
}

void label(const Canvas& c, const lv_area_t& a, const char* s, const lv_font_t& font,
           uint32_t color, lv_text_align_t align, lv_text_flag_t flag) {
  lv_draw_label_dsc_t d;
  lv_draw_label_dsc_init(&d);
  d.text  = s;
  d.font  = &font;
  d.color = lv_color_hex(color);
  d.align = align;
  d.flag  = flag;
  lv_draw_label(c.layer, &d, &a);
}

}  // namespace

lv_obj_t* create(lv_obj_t* parent, uint32_t background, lv_event_cb_t handler) {
  lv_obj_t* obj = lv_obj_create(parent);
  lv_obj_set_size(obj, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(obj, lv_color_hex(background), 0);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(obj, false);
  lv_obj_add_event_cb(obj, handler, LV_EVENT_ALL, nullptr);
  return obj;
}

Canvas::Canvas(lv_event_t* e) : layer(lv_event_get_layer(e)) {
  const lv_point_t o = origin(lv_event_get_target_obj(e));
  x = o.x;
  y = o.y;
}

lv_area_t Canvas::area(int bx, int by, int w, int h) const {
  return {x + bx, y + by, x + bx + w - 1, y + by + h - 1};
}

bool Canvas::shows(int bx, int by, int w, int h) const {
  const lv_area_t& clip = layer->_clip_area;
  return x + bx <= clip.x2 && x + bx + w > clip.x1 && y + by <= clip.y2 && y + by + h > clip.y1;
}

void box(const Canvas& c, int x, int y, int w, int h, uint32_t color, int radius, lv_opa_t opa) {
  if (w <= 0 || h <= 0 || !c.shows(x, y, w, h)) return;
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = lv_color_hex(color);
  d.bg_opa   = opa;
  d.radius   = radius;
  const lv_area_t a = c.area(x, y, w, h);
  lv_draw_rect(c.layer, &d, &a);
}

void text(const Canvas& c, int x, int y, int w, const char* s, const lv_font_t& font,
          uint32_t color, lv_text_align_t align) {
  if (!*s || !c.shows(x, y, w, font.line_height)) return;
  label(c, c.area(x, y, w, font.line_height), s, font, color, align, LV_TEXT_FLAG_EXPAND);
}

void paragraph(const Canvas& c, int x, int y, int w, const char* s, const lv_font_t& font,
               uint32_t color) {
  label(c, c.area(x, y, w, LV_VER_RES), s, font, color, LV_TEXT_ALIGN_LEFT, LV_TEXT_FLAG_NONE);
}

int text_width(const char* s, const lv_font_t& font) {
  lv_point_t size;
  lv_text_get_size(&size, s, &font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_EXPAND);
  return size.x;
}

const lv_font_t& fitting_font(const char* s, int w, const lv_font_t& largest) {
  for (const lv_font_t* font : {&lv_font_montserrat_24, &lv_font_montserrat_18,
                                &lv_font_montserrat_16, &lv_font_montserrat_14}) {
    if (font->line_height <= largest.line_height && text_width(s, *font) <= w) return *font;
  }
  return lv_font_montserrat_12;
}

void icon(const Canvas& c, int x, int y, const String& symbol) {
  constexpr int SIDE = icon_store::SIDE;
  if (!c.shows(x, y, SIDE, SIDE)) return;
  if (const lv_image_dsc_t* image = icon_store::find(symbol)) {
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = image;
    const lv_area_t a = c.area(x, y, SIDE, SIDE);
    lv_draw_image(c.layer, &d, &a);
    return;
  }
  const uint32_t hash = util::fnv1a(symbol.c_str(), symbol.length());
  box(c, x, y, SIDE, SIDE, DISCS[hash % (sizeof(DISCS) / sizeof(DISCS[0]))], LV_RADIUS_CIRCLE);
  char letters[3] = {};
  strncpy(letters, symbol.c_str(), 2);
  const lv_font_t& font = lv_font_montserrat_14;
  text(c, x, y + (SIDE - font.line_height) / 2, SIDE, letters, font, DARK, LV_TEXT_ALIGN_CENTER);
}

void star(const Canvas& c, int x, int y) {
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src     = &kStar;
  d.recolor = lv_color_hex(WARN);
  const lv_area_t a = c.area(x, y, 13, 13);
  if (c.shows(x, y, 13, 13)) lv_draw_image(c.layer, &d, &a);
}

void curve(const Canvas& c, int x, int y, const Curve& v) {
  if (v.n < 2 || !c.shows(x - 1, y - 1, v.w + 3, v.h + 3)) return;
  fill_below(c, x, y, v);

  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.color       = lv_color_hex(v.color);
  d.width       = 2;
  d.round_start = 1;
  d.round_end   = 1;
  // In pieces: LVGL copies the points of a line to the heap while drawing it.
  constexpr int PIECE = 12;
  lv_point_precise_t points[PIECE + 1];
  d.points = points;
  for (int from = 0; from + 1 < v.n; from += PIECE) {
    d.point_cnt = std::min(PIECE, v.n - 1 - from) + 1;
    int top = v.y[from], bottom = top;
    for (int i = 0; i < d.point_cnt; ++i) {
      const int py = v.y[from + i];
      points[i].x = c.x + x + curve_x(v, from + i);
      points[i].y = c.y + y + py;
      top    = std::min(top, py);
      bottom = std::max(bottom, py);
    }
    if (c.shows(x - 1, y + top - 1, v.w + 3, bottom - top + 3)) lv_draw_line(c.layer, &d);
  }
}

void button(const Canvas& c, const Button& b, const char* text_, const lv_font_t& font,
            uint32_t color, uint32_t text_color, bool pressed) {
  if (!c.shows(b.x, b.y, b.w, b.h)) return;
  box(c, b.x, b.y, b.w, b.h, color, 6);
  if (pressed) box(c, b.x, b.y, b.w, b.h, 0xffffff, 6, LV_OPA_30);
  text(c, b.x, b.y + (b.h - font.line_height) / 2, b.w, text_, font, text_color,
       LV_TEXT_ALIGN_CENTER);
}

lv_point_t touch_point(lv_event_t* e) {
  lv_point_t p = {-1, -1};
  if (lv_indev_t* touch = lv_indev_active()) lv_indev_get_point(touch, &p);
  const lv_point_t o = origin(lv_event_get_target_obj(e));
  return {p.x - o.x, p.y - o.y};
}

int button_at(lv_event_t* e, const Button* buttons, int n) {
  const lv_point_t p = touch_point(e);
  int best = -1, nearest = 11;
  for (int i = 0; i < n; ++i) {
    const Button& b = buttons[i];
    const int dx = std::max<int>({b.x - p.x, p.x - (b.x + b.w - 1), 0});
    const int dy = std::max<int>({b.y - p.y, p.y - (b.y + b.h - 1), 0});
    if (std::max(dx, dy) >= nearest) continue;
    nearest = std::max(dx, dy);
    best    = i;
  }
  return best;
}

void repaint(lv_obj_t* obj, int x, int y, int w, int h) {
  const lv_point_t o = origin(obj);
  const lv_area_t  a = {o.x + x, o.y + y, o.x + x + w - 1, o.y + y + h - 1};
  lv_obj_invalidate_area(obj, &a);
}

}  // namespace draw
