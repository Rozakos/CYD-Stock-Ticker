#include "confirm.h"

#include "draw.h"

namespace {

struct Question {
  const char* title;
  const char* text;
  const char* action;
  void (*yes)();
};
Question g_question;
int      g_pressed = -1;

constexpr int X = 28, Y = 46, W = 264, H = 148;
constexpr draw::Button BUTTONS[] = {{X + 14, Y + H - 48, 112, 36}, {X + 138, Y + H - 48, 112, 36}};

void paint(const draw::Canvas& c) {
  draw::box(c, X, Y, W, H, draw::CARD, 10);
  draw::text(c, X + 14, Y + 12, W - 28, g_question.title, lv_font_montserrat_18, draw::TEXT);
  draw::paragraph(c, X + 14, Y + 42, W - 28, g_question.text, lv_font_montserrat_14, draw::MUTED);
  draw::button(c, BUTTONS[0], "Cancel", lv_font_montserrat_16, draw::BUTTON, draw::TEXT, g_pressed == 0);
  draw::button(c, BUTTONS[1], g_question.action, lv_font_montserrat_16, draw::DOWN, draw::DARK, g_pressed == 1);
}

void on_event(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_target_obj(e);
  switch (lv_event_get_code(e)) {
    case LV_EVENT_DRAW_MAIN:
      paint(draw::Canvas(e));
      break;
    case LV_EVENT_PRESSED:
      g_pressed = draw::button_at(e, BUTTONS, 2);
      lv_obj_invalidate(obj);
      break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
      g_pressed = -1;
      lv_obj_invalidate(obj);
      break;
    case LV_EVENT_CLICKED: {
      const int button = draw::button_at(e, BUTTONS, 2);
      if (button < 0) break;
      lv_obj_delete_async(obj);
      if (button == 1) g_question.yes();
      break;
    }
    default:
      break;
  }
}

}  // namespace

namespace confirm {

void ask(const char* title, const char* question, const char* action, void (*yes)()) {
  g_question = {title, question, action, yes};
  lv_obj_t* obj = draw::create(lv_layer_top(), 0x000000, on_event);
  lv_obj_set_style_bg_opa(obj, LV_OPA_50, 0);
}

}  // namespace confirm
