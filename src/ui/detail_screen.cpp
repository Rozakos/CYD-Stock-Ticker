#include "detail_screen.h"

#include <math.h>
#include <time.h>

#include <algorithm>

#include "../config.h"
#include "../net/quote_store.h"
#include "../util/interpolate.h"
#include "../util/price_text.h"
#include "draw.h"
#include "list_screen.h"

namespace {

struct Range {
  const char* label;
  const char* api;   // value of ?range=
};
constexpr Range RANGES[] = {{"1D", "1d"}, {"1W", "1w"}, {"1M", "1mo"}, {"6M", "6mo"},
                            {"1Y", "1y"}, {"5Y", "5y"}, {"Max", "max"}};
constexpr int RANGE_COUNT = sizeof(RANGES) / sizeof(RANGES[0]);

constexpr draw::Button button_of_range(int i) { return {(int16_t)(8 + i * 44), 47, 40, 24}; }
constexpr draw::Button BUTTONS[] = {
    button_of_range(0), button_of_range(1), button_of_range(2), button_of_range(3),
    button_of_range(4), button_of_range(5), button_of_range(6), {274, 6, 38, 34}};
constexpr int BACK = RANGE_COUNT;

constexpr int CARD_X = 8, CARD_Y = 75, CARD_W = 304, CARD_H = 159;
// What the plot and its labels share, inside the padding of the card.
constexpr int INNER_X = CARD_X + 8, INNER_Y = CARD_Y + 8, INNER_W = CARD_W - 16;
constexpr int PLOT_H  = CARD_H - 16 - 18;   // the times stand below it
constexpr int SPINNER = 40;

constexpr int MAX_LINES  = 8;     // 5 steps, plus rounding at both ends
constexpr int MAX_POINTS = 140;   // of the drawn curve, one every 2 px

// Everything the chart shows, worked out once per reply.
struct Plot {
  int     x, w;                       // plot area inside the card; the prices stand left of it
  int     lines;                      // horizontal grid lines, with a price each
  char    price[MAX_LINES][16];
  int     times;
  int     time_x[4];                  // middle of each time label
  char    time[4][8];
  int     dividers;                   // opening and closing time of the exchange
  int     divider_x[2];
  int     curve_x, curve_w, points;
  uint8_t curve[MAX_POINTS];
};
Plot g_plot;

QuoteStore* g_store  = nullptr;
lv_obj_t*   g_screen = nullptr;   // exists only while the chart is open
lv_timer_t* g_spin   = nullptr;
String      g_symbol;
char        g_price[16];
char        g_change[20];
bool        g_up      = true;
int         g_pressed = -1;

// Ready and Failed describe the last thing the user asked for. New prices load
// the shown range again behind the scenes, whatever the state.
enum class State : uint8_t { Loading, Ready, Failed };
State    g_state;
int      g_shown   = 0;      // range of g_plot
int      g_wanted  = 0;      // range of the highlighted button
bool     g_waiting = false;  // for request g_request
uint32_t g_request = 0;
uint32_t g_prices  = 0;      // QuoteStore::revision() the chart was asked for

int line_y(int i) { return PLOT_H * i / (g_plot.lines - 1); }

// ---- From a reply to a plot ----------------------------------------------------

void add_time(Plot& p, int x, time_t t, const char* format, bool local) {
  struct tm tm;
  if (local) localtime_r(&t, &tm);
  else       gmtime_r(&t, &tm);
  p.time_x[p.times] = x;
  strftime(p.time[p.times++], sizeof(p.time[0]), format, &tm);
}

// 1D: the axis is the whole trading day and the curve ends at the last trade.
// Every point stands at its own time.
void place_by_time(Plot& p, const History& h, time_t opens, time_t closes, float* x) {
  auto at = [&](time_t t) { return (int)((int64_t)p.w * (t - opens) / (closes - opens)); };
  for (int i = 0; i < h.count; ++i) x[i] = h.times[i] - opens;
  p.curve_x = std::max(0, at(h.times[0]));
  p.curve_w = std::min(p.w, at(h.times[h.count - 1])) - p.curve_x;

  for (const time_t t : {h.session_open, h.session_close}) {
    if (t > opens && t < closes) p.divider_x[p.dividers++] = at(t);
  }
  add_time(p, 0, opens, "%H:%M", true);
  for (int i = 0; i < p.dividers; ++i) {
    add_time(p, p.divider_x[i], i == 0 ? h.session_open : h.session_close, "%H:%M", true);
  }
  if (!p.dividers) add_time(p, p.w / 2, opens + (closes - opens) / 2, "%H:%M", true);
  add_time(p, p.w, closes, "%H:%M", true);
}

// Everything else: evenly spaced points, with the time or date of the first, the
// middle and the last one. Coins come here for 1D too, they trade all day.
void place_evenly(Plot& p, const History& h) {
  p.curve_x = 0;
  p.curve_w = p.w;
  const bool  day  = h.range == "1d";
  const long  days = (h.times[h.count - 1] - h.times[0]) / 86400;
  const char* format = day ? "%H:%M" : days > 730 ? "%Y" : days > 365 ? "%b %y" : "%d %b";
  for (const int i : {0, (h.count - 1) / 2, h.count - 1}) {
    add_time(p, p.w * i / (h.count - 1), h.times[i], format, day);
  }
}

// True when 1D can be drawn against the clock: a trading day is known and the
// times run forward inside it.
bool trading_day(const History& h, time_t& opens, time_t& closes) {
  if (h.range != "1d") return false;
  opens  = h.window_open ? h.window_open : h.session_open;
  closes = h.window_open ? h.window_close : h.session_close;
  if (!opens || closes <= opens || h.times[h.count - 1] <= opens) return false;
  for (int i = 0; i + 1 < h.count; ++i) {
    if (h.times[i + 1] <= h.times[i]) return false;
  }
  return true;
}

void load_plot(const History& h) {
  Plot& p = g_plot;
  p = {};

  // Scale. A price that hardly moves is a flat line, not a magnified one.
  const auto range = std::minmax_element(h.closes, h.closes + h.count);
  float low = *range.first, high = *range.second;
  const float least = high * 0.0005f;
  if (high - low < least) {
    low  = (low + high - least) / 2;
    high = low + least;
  }
  const util::AxisStep step = util::axis_step(high - low);
  low  = floorf(low / step.size + 0.001f) * step.size;
  high = ceilf(high / step.size - 0.001f) * step.size;
  p.lines = std::min<int>(lroundf((high - low) / step.size) + 1, MAX_LINES);

  int widest = 0;
  for (int i = 0; i < p.lines; ++i) {
    util::format_number(p.price[i], sizeof(p.price[i]), high - i * step.size, step.decimals);
    widest = std::max(widest, draw::text_width(p.price[i], lv_font_montserrat_12));
  }
  p.x = widest + 6;
  p.w = INNER_W - p.x;

  float  x[cfg::HISTORY_POINTS];
  time_t opens = 0, closes = 0;
  const bool by_time = trading_day(h, opens, closes);
  if (by_time) place_by_time(p, h, opens, closes, x);
  else         place_evenly(p, h);

  float smooth[MAX_POINTS];
  p.curve_w = std::max(p.curve_w, 2);
  p.points  = std::min(p.curve_w / 2 + 1, MAX_POINTS);
  util::smooth_curve(by_time ? x : nullptr, h.closes, h.count, smooth, p.points);
  for (int i = 0; i < p.points; ++i) {
    const float y = (high - smooth[i]) / (high - low) * PLOT_H;
    p.curve[i] = (uint8_t)std::min<float>(PLOT_H, std::max(0.0f, y + 0.5f));
  }
}

// ---- Painting --------------------------------------------------------------------

uint32_t accent() { return g_up ? draw::UP : draw::DOWN; }

void paint_header(const draw::Canvas& c) {
  if (!c.shows(0, 0, cfg::SCREEN_W, 47)) return;
  draw::icon(c, 8, 5, g_symbol);
  const lv_font_t& price_font = draw::fitting_font(g_price, 124, lv_font_montserrat_24);
  const int price_x = BUTTONS[BACK].x - 10 - draw::text_width(g_price, price_font);
  const int room    = price_x - 52 - 6;
  const lv_font_t& symbol_font = draw::fitting_font(g_symbol.c_str(), room, lv_font_montserrat_18);
  draw::text(c, 52, 14 - symbol_font.line_height / 2, room, g_symbol.c_str(), symbol_font, draw::TEXT);
  draw::text(c, 52, 26, room, g_change, lv_font_montserrat_14, accent());
  draw::text(c, price_x, 23 - price_font.line_height / 2, 124, g_price, price_font, draw::TEXT);
}

void paint_plot(const draw::Canvas& c) {
  const Plot& p = g_plot;
  const lv_font_t& font = lv_font_montserrat_12;
  const int left = INNER_X + p.x;
  for (int i = 0; i < p.lines; ++i) {
    const int y = INNER_Y + line_y(i);
    draw::box(c, left, y, p.w, 1, draw::BUTTON, 0, LV_OPA_60);
    draw::text(c, INNER_X, y - font.line_height / 2, p.x - 6, p.price[i], font, draw::MUTED,
               LV_TEXT_ALIGN_RIGHT);
  }
  for (int i = 0; i < p.dividers; ++i) {
    draw::box(c, left + p.divider_x[i], INNER_Y, 1, PLOT_H, draw::MUTED, 0, LV_OPA_40);
  }
  draw::curve(c, left + p.curve_x, INNER_Y,
              {p.curve, p.points, p.curve_w, PLOT_H, accent(), LV_OPA_70});
  // The last price, as a dot that stays inside the plot.
  const int dot_x = std::min(p.w - 4, p.curve_x + p.curve_w);
  const int dot_y = std::min(PLOT_H - 4, std::max(4, (int)p.curve[p.points - 1]));
  draw::box(c, left + dot_x - 4, INNER_Y + dot_y - 4, 8, 8, accent(), LV_RADIUS_CIRCLE);

  for (int i = 0; i < p.times; ++i) {
    const int w = draw::text_width(p.time[i], font);
    const int x = std::min(INNER_W - w, std::max(0, p.x + p.time_x[i] - w / 2));
    draw::text(c, INNER_X + x, INNER_Y + PLOT_H + 5, w, p.time[i], font, draw::MUTED);
  }
}

void paint_spinner(const draw::Canvas& c) {
  lv_draw_arc_dsc_t d;
  lv_draw_arc_dsc_init(&d);
  d.color       = lv_color_hex(draw::MUTED);
  d.width       = 4;
  d.rounded     = 1;
  d.radius      = SPINNER / 2;
  d.center      = {c.x + CARD_X + CARD_W / 2, c.y + CARD_Y + CARD_H / 2};
  d.start_angle = (millis() / 3) % 360;
  d.end_angle   = d.start_angle + 90;
  lv_draw_arc(c.layer, &d);
}

void paint(const draw::Canvas& c) {
  paint_header(c);
  draw::button(c, BUTTONS[BACK], LV_SYMBOL_LEFT, lv_font_montserrat_16, draw::BUTTON, draw::TEXT,
               g_pressed == BACK);
  for (int i = 0; i < RANGE_COUNT; ++i) {
    const bool on = i == g_wanted;
    draw::button(c, BUTTONS[i], RANGES[i].label, lv_font_montserrat_12, on ? accent() : draw::BUTTON,
                 on ? draw::DARK : draw::TEXT, i == g_pressed);
  }
  if (!c.shows(CARD_X, CARD_Y, CARD_W, CARD_H)) return;
  draw::box(c, CARD_X, CARD_Y, CARD_W, CARD_H, draw::CARD, 10);
  switch (g_state) {
    case State::Loading: paint_spinner(c); break;
    case State::Ready:   paint_plot(c); break;
    case State::Failed:
      draw::text(c, CARD_X, CARD_Y + CARD_H / 2 - 10, CARD_W, "no data", lv_font_montserrat_18,
                 draw::DOWN, LV_TEXT_ALIGN_CENTER);
      break;
  }
}

// ---- Behaviour -----------------------------------------------------------------------

void set_change(float percent) {
  if (isnan(percent)) percent = 0;
  g_up = percent >= 0;
  snprintf(g_change, sizeof(g_change), "%s %+.2f%%", g_up ? LV_SYMBOL_UP : LV_SYMBOL_DOWN, percent);
}

void request(int range) {
  g_prices  = g_store->revision();
  g_request = g_store->requestHistory(g_symbol, RANGES[range].api);
  g_waiting = true;
}

// What the user asked for, with an empty chart and a spinner until it is here.
void ask_for(int range) {
  g_wanted = range;
  g_state  = State::Loading;
  lv_timer_resume(g_spin);
  lv_obj_invalidate(g_screen);
  request(range);
}

void show_history(const History& h) {
  g_shown = g_wanted;
  g_state = State::Ready;
  load_plot(h);

  // A longer range shows its own gain, from the first to the last point. 1D
  // compares with yesterday's close like the list does, so that a day that
  // opened far lower and climbs since still reads red.
  Quote live;
  const bool have_live = g_store->quote(g_symbol, live) && live.fresh;
  const float last = h.closes[h.count - 1];
  float base = h.closes[0];
  if (h.range == "1d") {
    if (h.prev_close > 0)                        base = h.prev_close;
    else if (have_live && live.changePct > -100) base = live.last / (1 + live.changePct / 100);
  }
  set_change((last - base) / base * 100);
  util::format_price(g_price, sizeof(g_price), have_live ? live.shownPrice() : last);
  lv_obj_invalidate(g_screen);
}

void on_touch(int button) {
  if (button < 0) return;
  if (button == BACK) {
    list_screen::show();
  } else if (button != g_wanted || g_state == State::Failed) {
    ask_for(button);
  }
}

void on_event(lv_event_t* e) {
  switch (lv_event_get_code(e)) {
    case LV_EVENT_DRAW_MAIN:
      paint(draw::Canvas(e));
      break;
    case LV_EVENT_PRESSED:
      g_pressed = draw::button_at(e, BUTTONS, RANGE_COUNT + 1);
      draw::repaint(g_screen, 0, 0, cfg::SCREEN_W, CARD_Y);
      break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
      g_pressed = -1;
      draw::repaint(g_screen, 0, 0, cfg::SCREEN_W, CARD_Y);
      break;
    case LV_EVENT_CLICKED:
      on_touch(draw::button_at(e, BUTTONS, RANGE_COUNT + 1));
      break;
    case LV_EVENT_SCREEN_UNLOADED:
      lv_timer_delete(g_spin);
      lv_obj_delete_async(g_screen);
      g_screen = nullptr;
      break;
    default:
      break;
  }
}

void spin(lv_timer_t* timer) {
  if (g_state != State::Loading) lv_timer_pause(timer);
  draw::repaint(g_screen, CARD_X + (CARD_W - SPINNER) / 2 - 1, CARD_Y + (CARD_H - SPINNER) / 2 - 1,
                SPINNER + 2, SPINNER + 2);
}

}  // namespace

namespace detail_screen {

void show(QuoteStore* store, const String& symbol) {
  if (g_screen) return;
  g_store   = store;
  g_symbol  = symbol;
  g_pressed = -1;
  g_shown   = 0;
  g_screen  = draw::create(nullptr, draw::DARK, on_event);
  g_spin    = lv_timer_create(spin, 40, nullptr);

  // The price is known already, only the chart has to be loaded.
  Quote live;
  g_price[0] = g_change[0] = '\0';
  g_up = true;
  if (g_store->quote(symbol, live) && live.fresh) {
    util::format_price(g_price, sizeof(g_price), live.shownPrice());
    set_change(live.shownChange());
  }
  ask_for(0);
  lv_screen_load(g_screen);
}

void tick() {
  if (!g_screen) return;
  if (g_waiting) {
    History h;
    switch (g_store->history(g_request, h)) {
      case QuoteStore::Fetch::Waiting:
        return;
      case QuoteStore::Fetch::Ready:
        show_history(h);
        break;
      case QuoteStore::Fetch::Failed:
        if (g_state != State::Loading) break;   // keep the chart that is there
        g_state  = State::Failed;
        g_wanted = g_shown;
        lv_obj_invalidate(g_screen);
        break;
    }
    g_waiting = false;
  } else if (g_store->revision() != g_prices) {
    // New prices: load the shown range again. The chart stays up meanwhile.
    request(g_shown);
  }
}

}  // namespace detail_screen
