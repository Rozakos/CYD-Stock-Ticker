#pragma once

#include <Arduino.h>
#include <lvgl.h>

// The screens paint themselves with these calls instead of being built from
// LVGL widgets. Widgets took 3 KB of heap per stock and 15 KB for the chart, on
// a board that has about 19 KB to spare; painting keeps nothing.
namespace draw {

inline constexpr uint32_t TEXT   = 0xe7eef7;
inline constexpr uint32_t MUTED  = 0x8a98ad;
inline constexpr uint32_t DARK   = 0x0b0f17;   // the screen, and text on bright colours
inline constexpr uint32_t CARD   = 0x16202d;
inline constexpr uint32_t BUTTON = 0x2a3548;
inline constexpr uint32_t UP     = 0x4ade80;
inline constexpr uint32_t DOWN   = 0xf87171;
inline constexpr uint32_t WARN   = 0xfbbf24;

// An object without children: `handler` gets all its events, LV_EVENT_DRAW_MAIN
// and the touches among them. Without a parent it is a screen of its own.
lv_obj_t* create(lv_obj_t* parent, uint32_t background, lv_event_cb_t handler);

// What a draw event paints on. All positions are relative to (x, y), the top
// left corner of the object, or of its content once that is scrolled.
struct Canvas {
  explicit Canvas(lv_event_t* e);
  lv_area_t area(int bx, int by, int w, int h) const;
  // LVGL paints the screen in strips of 16 lines. False when this box is not in
  // the current one, so that nothing has to be worked out for it.
  bool shows(int bx, int by, int w, int h) const;

  lv_layer_t* layer;
  int         x, y;
};

void box(const Canvas& c, int x, int y, int w, int h, uint32_t color,
         int radius = 0, lv_opa_t opa = LV_OPA_COVER);

// One line of text; `y` is the top of the line.
void text(const Canvas& c, int x, int y, int w, const char* s, const lv_font_t& font,
          uint32_t color, lv_text_align_t align = LV_TEXT_ALIGN_LEFT);
// Text that wraps at `w`.
void paragraph(const Canvas& c, int x, int y, int w, const char* s, const lv_font_t& font,
               uint32_t color);
int text_width(const char* s, const lv_font_t& font);
// The largest font in which `s` is at most `w` wide, from `largest` down to 12 px.
const lv_font_t& fitting_font(const char* s, int w, const lv_font_t& largest);

// The company icon (icon_store::SIDE px), or two letters while there is none.
void icon(const Canvas& c, int x, int y, const String& symbol);
// 13 px, marks a favourite.
void star(const Canvas& c, int x, int y);

// A line with a fading area below it, inside a box of `w` x `h` px.
struct Curve {
  const uint8_t* y;       // px from the top of the box, `n` of them evenly spaced
  int            n;
  int            w, h;
  uint32_t       color;
  lv_opa_t       fill;    // of the area, at the top of the box
};
void curve(const Canvas& c, int x, int y, const Curve& v);

struct Button {
  int16_t x, y, w, h;
};
void button(const Canvas& c, const Button& b, const char* label, const lv_font_t& font,
            uint32_t color, uint32_t text_color, bool pressed);
// The button that a touch event is on, or -1. Fingers are wider than buttons: a
// touch up to 10 px beside one counts too.
int button_at(lv_event_t* e, const Button* buttons, int n);
// Where the finger is, relative to the object (scrolled content included).
lv_point_t touch_point(lv_event_t* e);
// Repaints one box of an object.
void repaint(lv_obj_t* obj, int x, int y, int w, int h);

}  // namespace draw
