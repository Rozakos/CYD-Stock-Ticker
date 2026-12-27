#include "list_screen.h"

#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include <algorithm>
#include <vector>

#include "../config.h"
#include "../net/icon_store.h"
#include "../net/quote_store.h"
#include "../power/battery.h"
#include "../settings/settings_store.h"
#include "../util/interpolate.h"
#include "../util/price_text.h"
#include "confirm.h"
#include "detail_screen.h"
#include "draw.h"
#include "settings_screen.h"

namespace {

QuoteStore*    g_store    = nullptr;
SettingsStore* g_settings = nullptr;

lv_obj_t* g_screen = nullptr;
lv_obj_t* g_list   = nullptr;
lv_obj_t* g_bar    = nullptr;   // above the list, so it gets the touch where both reach

constexpr int BAR_H        = 22;
constexpr int GAP          = 4;
constexpr int ROW_X        = 6;
constexpr int ROW_W        = cfg::SCREEN_W - 2 * ROW_X;
constexpr int ROW_H        = 50;
constexpr int ROW_STEP     = ROW_H + GAP;
constexpr int VISIBLE_ROWS = (cfg::SCREEN_H - BAR_H) / ROW_STEP;   // 4

constexpr int ICON_X   = 15;
constexpr int SYMBOL_X = 58, SYMBOL_W = 66;
constexpr int CURVE_X  = 130, CURVE_W = 90, CURVE_H = 27;
constexpr int PRICE_X  = 226, PRICE_W = 80;

// Drawn points of the small curve: three pieces between two closing prices.
constexpr int CURVE_POINTS = (cfg::SPARKLINE_POINTS - 1) * 3 + 1;

// Outside regular trading hours the screen turns purple.
struct Palette {
  uint32_t screen, bar, row, pressed;
};
constexpr Palette DAY   = {draw::DARK, 0x07090d, draw::CARD, 0x223349};
constexpr Palette NIGHT = {0x0d0a1e, 0x0a0718, 0x1c1836, 0x2b2452};

Session g_session = Session::Unknown;

bool night() { return g_session != Session::Unknown && g_session != Session::Regular; }
const Palette& palette() { return night() ? NIGHT : DAY; }

// ---- Rows ------------------------------------------------------------------

// What a row shows. The next prices are compared with it, so that only the
// parts that changed are painted again.
struct Row {
  String  symbol;
  bool    favourite  = false;
  int8_t  direction  = 0;                 // 1 up, -1 down, 0 no price yet
  char    price[16]  = "";
  char    change[16] = "";
  uint8_t points     = 0;
  uint8_t curve[CURVE_POINTS] = {};       // px from the top of the curve's box
};
std::vector<Row> g_rows;
int g_pressed = -1;

void load_curve(const Quote& q, Row& r) {
  if (q.closeCount < 2) return;
  const auto range = std::minmax_element(q.closes, q.closes + q.closeCount);
  const float lo = *range.first, hi = *range.second;
  float smooth[CURVE_POINTS];
  r.points = (q.closeCount - 1) * 3 + 1;
  util::smooth_curve(nullptr, q.closes, q.closeCount, smooth, r.points);
  for (int i = 0; i < r.points; ++i) {
    const float below_top = hi > lo ? (hi - smooth[i]) / (hi - lo) : 0.5f;
    r.curve[i] = 2 + (int)(below_top * (CURVE_H - 3));
  }
}

Row make_row(const Quote& q, bool favourite) {
  Row r;
  r.symbol    = q.symbol;
  r.favourite = favourite;
  strcpy(r.price, "--");
  if (!q.fresh) return r;
  const float change = isnan(q.shownChange()) ? 0.0f : q.shownChange();
  r.direction = change >= 0 ? 1 : -1;
  util::format_price(r.price, sizeof(r.price), q.shownPrice());
  snprintf(r.change, sizeof(r.change), "%s %+.2f%%",
           change >= 0 ? LV_SYMBOL_UP : LV_SYMBOL_DOWN, change);
  load_curve(q, r);
  return r;
}

void repaint(size_t row, int x, int w) {
  draw::repaint(g_list, x, GAP + row * ROW_STEP, w, ROW_H);
}

void set_row(size_t i, const Row& next) {
  const Row& now = g_rows[i];
  if (next.symbol != now.symbol || next.favourite != now.favourite) {
    repaint(i, ROW_X, CURVE_X - ROW_X);
  }
  if (next.direction != now.direction || next.points != now.points ||
      memcmp(next.curve, now.curve, sizeof(now.curve)) != 0) {
    repaint(i, CURVE_X - 1, PRICE_X - CURVE_X);
  }
  if (strcmp(next.price, now.price) != 0 || strcmp(next.change, now.change) != 0) {
    repaint(i, PRICE_X, PRICE_W);
  }
  g_rows[i] = next;
}

void set_session(Session session) {
  if (session == g_session) return;
  g_session = session;
  lv_obj_set_style_bg_color(g_list, lv_color_hex(palette().screen), 0);
  lv_obj_set_style_bg_color(g_bar, lv_color_hex(palette().bar), 0);
}

void load_rows() {
  Session session = Session::Unknown;
  bool    resized = false;
  g_store->read([&](const std::vector<Quote>& quotes) {
    resized = quotes.size() != g_rows.size();
    g_rows.resize(quotes.size());
    size_t at = 0;
    for (const bool favourite : {true, false}) {   // favourites come first
      for (const Quote& q : quotes) {
        if (g_settings->isFavourite(q.symbol) != favourite || at >= g_rows.size()) continue;
        set_row(at++, make_row(q, favourite));
      }
    }
    for (const Quote& q : quotes) {
      if (session == Session::Unknown && q.fresh) session = q.session;
    }
  });
  set_session(session);
  if (resized) {
    g_pressed = -1;
    lv_obj_refresh_self_size(g_list);
    lv_obj_readjust_scroll(g_list, LV_ANIM_OFF);
    lv_obj_invalidate(g_list);
  }
}

void paint_row(const draw::Canvas& c, int y, const Row& r, bool pressed) {
  if (!c.shows(ROW_X, y, ROW_W, ROW_H)) return;
  draw::box(c, ROW_X, y, ROW_W, ROW_H, pressed ? palette().pressed : palette().row, 8);
  draw::icon(c, ICON_X, y + (ROW_H - icon_store::SIDE) / 2, r.symbol);

  const char* symbol = r.symbol.c_str();
  const lv_font_t& symbol_font = draw::fitting_font(symbol, SYMBOL_W, lv_font_montserrat_18);
  const int symbol_y = y + (ROW_H - symbol_font.line_height) / 2;
  draw::text(c, SYMBOL_X, symbol_y, SYMBOL_W, symbol, symbol_font, draw::TEXT);
  if (r.favourite) draw::star(c, SYMBOL_X, y + 3);

  const uint32_t color = r.direction < 0 ? draw::DOWN : draw::UP;
  draw::curve(c, CURVE_X, y + 11, {r.curve, r.points, CURVE_W, CURVE_H, color, LV_OPA_50});

  const lv_font_t& price_font = draw::fitting_font(r.price, PRICE_W, lv_font_montserrat_18);
  draw::text(c, PRICE_X, y + 15 - price_font.line_height / 2, PRICE_W, r.price, price_font,
             r.direction ? draw::TEXT : draw::MUTED, LV_TEXT_ALIGN_RIGHT);
  const lv_font_t& change_font = draw::fitting_font(r.change, PRICE_W, lv_font_montserrat_16);
  draw::text(c, PRICE_X, y + 35 - change_font.line_height / 2, PRICE_W, r.change, change_font,
             color, LV_TEXT_ALIGN_RIGHT);
}

void paint_list(const draw::Canvas& c) {
  for (size_t i = 0; i < g_rows.size(); ++i) {
    paint_row(c, GAP + i * ROW_STEP, g_rows[i], (int)i == g_pressed);
  }
  if (!g_rows.empty()) return;
  draw::text(c, 0, 80, cfg::SCREEN_W, "No stocks yet", lv_font_montserrat_18, draw::TEXT,
             LV_TEXT_ALIGN_CENTER);
  draw::text(c, 0, 106, cfg::SCREEN_W, "Add some on the settings page: tap " LV_SYMBOL_SETTINGS,
             lv_font_montserrat_14, draw::MUTED, LV_TEXT_ALIGN_CENTER);
}

int touched_row(lv_event_t* e) {
  const int row = (draw::touch_point(e).y - GAP / 2) / ROW_STEP;
  return row >= 0 && row < (int)g_rows.size() ? row : -1;
}

void press(int row) {
  if (g_pressed >= 0) repaint(g_pressed, ROW_X, ROW_W);
  g_pressed = row;
  if (g_pressed >= 0) repaint(g_pressed, ROW_X, ROW_W);
}

void on_list(lv_event_t* e) {
  switch (lv_event_get_code(e)) {
    case LV_EVENT_DRAW_MAIN:
      paint_list(draw::Canvas(e));
      break;
    case LV_EVENT_GET_SELF_SIZE:
      lv_event_get_self_size_info(e)->y = GAP / 2 + g_rows.size() * ROW_STEP;
      break;
    case LV_EVENT_PRESSED:
      press(touched_row(e));
      break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
    case LV_EVENT_SCROLL_BEGIN:
      press(-1);
      break;
    case LV_EVENT_CLICKED: {
      const int row = touched_row(e);
      if (row >= 0) detail_screen::show(g_store, g_rows[row].symbol);
      break;
    }
    case LV_EVENT_LONG_PRESSED: {
      const int row = touched_row(e);
      if (row < 0) break;
      g_settings->toggleFavourite(g_rows[row].symbol);
      press(-1);
      load_rows();
      // The rest of this touch means nothing, or letting go would open the chart.
      if (lv_indev_t* touch = lv_indev_active()) lv_indev_wait_release(touch);
      break;
    }
    default:
      break;
  }
}

// More stocks than fit: move on by one row, and back to the top at the end. Not
// while somebody is using the screen.
void scroll_on(lv_timer_t*) {
  if ((int)g_rows.size() <= VISIBLE_ROWS || lv_screen_active() != g_screen) return;
  if (lv_display_get_inactive_time(nullptr) < 15000) return;
  const int left = lv_obj_get_scroll_bottom(g_list);
  const int y    = lv_obj_get_scroll_y(g_list);
  lv_obj_scroll_to_y(g_list, left > 0 ? y + std::min(left, ROW_STEP) : 0, LV_ANIM_ON);
}

// ---- Status bar --------------------------------------------------------------

// Plain bytes, compared as a whole with what is on the screen.
struct Status {
  bool     online;
  Session  session;
  char     text[24];
  uint32_t color;
  char     battery[16];
  uint32_t battery_color;
};
Status g_status;

// Value of the holdings and how it moved today, "$1,932 +2.77%". Uses the prices
// on the screen, so moves outside trading hours count. False without holdings.
bool portfolio(Status& s) {
  float total = 0, before = 0;
  g_store->read([&](const std::vector<Quote>& quotes) {
    for (const Quote& q : quotes) {
      const float shares = q.fresh ? g_settings->shares(q.symbol) : 0;
      if (shares <= 0) continue;
      total  += shares * q.shownPrice();
      before += shares * (q.changePct > -100 ? q.last / (1 + q.changePct / 100) : q.last);
    }
  });
  if (before <= 0) return false;
  const float change    = (total - before) / before * 100;
  const bool  thousands = total >= 1000000;
  char value[16];
  util::format_number(value, sizeof(value), thousands ? total / 1000 : total, 0);
  snprintf(s.text, sizeof(s.text), "$%s%s %s%.2f%%", value, thousands ? "k" : "",
           change >= 0 ? LV_SYMBOL_UP : LV_SYMBOL_DOWN, fabsf(change));
  s.color = change >= 0 ? draw::UP : draw::DOWN;
  return true;
}

// Why there are no prices, how old they are, the holdings or the time of the
// last update, in this order.
void load_status_text(Status& s) {
  const time_t updated = g_store->lastUpdate(), now = time(nullptr);
  s.color = draw::WARN;
  if (updated == 0) {
    snprintf(s.text, sizeof(s.text), "%s", g_store->problem().c_str());
    return;
  }
  // Before the first time sync the clock counts from 1970.
  const bool clocks = updated > 1000000000 && now > 1000000000;
  if (clocks && now - updated > (time_t)g_settings->refreshSeconds() * 2 + 5) {
    snprintf(s.text, sizeof(s.text), "stale %lds", (long)(now - updated));
    return;
  }
  if (portfolio(s)) return;
  struct tm t;
  localtime_r(&updated, &t);
  strftime(s.text, sizeof(s.text), "%H:%M:%S", &t);
  s.color = draw::MUTED;
}

void load_battery(Status& s) {
  const PowerSettings p = g_settings->power();
  if (!p.battery) return;
  const battery::State b = battery::state(p.batteryCal);
  if (!b.valid) {   // wire not connected
    strcpy(s.battery, LV_SYMBOL_BATTERY_EMPTY " ?");
    s.battery_color = draw::WARN;
    return;
  }
  const char* icon = b.percent > 80   ? LV_SYMBOL_BATTERY_FULL
                     : b.percent > 55 ? LV_SYMBOL_BATTERY_3
                     : b.percent > 30 ? LV_SYMBOL_BATTERY_2
                     : b.low          ? LV_SYMBOL_WARNING
                                      : LV_SYMBOL_BATTERY_1;
  // "~": estimated from the voltage.
  snprintf(s.battery, sizeof(s.battery), "%s ~%d%%", icon, b.percent);
  s.battery_color = b.low ? draw::DOWN : draw::MUTED;
}

void load_status() {
  Status next;
  memset(&next, 0, sizeof(next));
  next.online  = WiFi.status() == WL_CONNECTED;
  next.session = g_session;
  load_status_text(next);
  load_battery(next);
  if (memcmp(&next, &g_status, sizeof(next)) == 0) return;
  g_status = next;
  lv_obj_invalidate(g_bar);
}

// The long or the short form.
const char* title(Session session, bool brief) {
  switch (session) {
    case Session::Pre:     return brief ? "PRE" : "PREMARKET";
    case Session::Regular: return brief ? "OPEN" : "MARKET OPEN";
    case Session::Post:    return brief ? "AFTER" : "AFTER HOURS";
    case Session::Closed:  return brief ? "CLOSED" : "MARKET CLOSED";
    default:               return "MARKETS";
  }
}

void paint_bar(const draw::Canvas& c) {
  const lv_font_t& font = lv_font_montserrat_14;
  constexpr int LEFT = 12, RIGHT = cfg::SCREEN_W - 12;
  // A sun, or a moon outside trading hours, in front of the title.
  constexpr int SUN = 12;
  const int sun_room = g_status.session == Session::Unknown ? 0 : SUN + 6;

  struct Part {
    const char* text;
    uint32_t    color;
    int         w;
  };
  Part parts[] = {
      {g_status.online ? LV_SYMBOL_WIFI : LV_SYMBOL_CLOSE " no link",
       g_status.online ? draw::UP : draw::DOWN, 0},
      {"", draw::MUTED, 0},   // the title, see below
      {g_status.text, g_status.color, 0},
      {g_status.battery, g_status.battery_color, 0},
      {LV_SYMBOL_SETTINGS, draw::MUTED, 0},
  };
  Part& heading = parts[1];

  // Equal gaps between the parts. When they get too small the title gives way:
  // first to its short form, then altogether.
  int gap = 0;
  for (const char* text : {title(g_status.session, false), title(g_status.session, true), ""}) {
    heading.text = text;
    int used = 0, count = 0;
    for (Part& p : parts) {
      if (!*p.text) continue;
      p.w = draw::text_width(p.text, font) + (&p == &heading ? sun_room : 0);
      used += p.w;
      ++count;
    }
    gap = (RIGHT - LEFT - used) / (count - 1);
    if (gap >= 8) break;
  }

  int x = LEFT;
  const int y = (BAR_H - font.line_height) / 2;
  for (const Part& p : parts) {
    if (!*p.text) continue;
    if (&p == &heading && sun_room) {
      draw::box(c, x, 5, SUN, SUN, draw::WARN, LV_RADIUS_CIRCLE);
      if (night()) draw::box(c, x + 4, 2, SUN, SUN, palette().bar, LV_RADIUS_CIRCLE);
      draw::text(c, x + sun_room, y, p.w, p.text, font, p.color);
    } else {
      draw::text(c, x, y, p.w, p.text, font, p.color);
    }
    x += p.w + gap;
  }
}

void forget_wifi() {
  g_settings->setWifi("", "");
  delay(150);   // let the file system finish
  ESP.restart();
}

// The two ends of the bar are buttons.
constexpr draw::Button BAR_BUTTONS[] = {{0, 0, 60, BAR_H}, {cfg::SCREEN_W - 60, 0, 60, BAR_H}};

void on_bar(lv_event_t* e) {
  switch (lv_event_get_code(e)) {
    case LV_EVENT_DRAW_MAIN:
      paint_bar(draw::Canvas(e));
      break;
    case LV_EVENT_CLICKED:
      switch (draw::button_at(e, BAR_BUTTONS, 2)) {
        case 0:
          confirm::ask("Reset WiFi",
                       "Forget the saved network and restart into setup mode (QR code)?",
                       "Reset", forget_wifi);
          break;
        case 1:
          settings_screen::show(g_settings);
          break;
        default:
          break;
      }
      break;
    default:
      break;
  }
}

}  // namespace

namespace list_screen {

void init(QuoteStore* store, SettingsStore* settings) {
  g_store    = store;
  g_settings = settings;
  g_screen   = lv_obj_create(nullptr);   // the list and the bar cover all of it

  g_list = draw::create(g_screen, palette().screen, on_list);
  lv_obj_set_pos(g_list, 0, BAR_H);
  lv_obj_set_size(g_list, cfg::SCREEN_W, cfg::SCREEN_H - BAR_H);
  lv_obj_set_scrollable(g_list, true);
  lv_obj_set_scroll_dir(g_list, LV_DIR_VER);
  lv_obj_set_style_width(g_list, 2, LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_all(g_list, 2, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_color(g_list, lv_color_hex(draw::MUTED), LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(g_list, LV_OPA_50, LV_PART_SCROLLBAR);

  g_bar = draw::create(g_screen, palette().bar, on_bar);
  lv_obj_set_size(g_bar, cfg::SCREEN_W, BAR_H);
  lv_obj_set_ext_click_area(g_bar, 8);   // the bar is thinner than a finger

  lv_timer_create(scroll_on, 4000, nullptr);
}

void show() { lv_screen_load(g_screen); }

void tick() {
  if (lv_screen_active() != g_screen) return;
  static uint32_t prices = 0, settings = 0, icons = 0, status_at = 0;

  const uint32_t new_prices = g_store->revision(), new_settings = g_settings->revision();
  const bool     changed    = new_prices != prices || new_settings != settings;
  if (changed) {
    prices   = new_prices;
    settings = new_settings;
    load_rows();
  }
  if (changed || status_at == 0 || millis() - status_at >= 1000) {
    status_at = millis();
    load_status();
  }
  if (icon_store::revision() != icons) {
    icons = icon_store::revision();
    lv_area_t a;
    lv_obj_get_coords(g_list, &a);
    a.x1 += ICON_X;
    a.x2 = a.x1 + icon_store::SIDE - 1;
    lv_obj_invalidate_area(g_list, &a);
  }
}

}  // namespace list_screen
