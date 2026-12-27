// Uses the screens like a finger does and checks what they answer. Build it with
// the simulator, run it without arguments; it needs no window and no network:
//   cmake -S sim -B sim/build -DSIM_HEADLESS=ON && cmake --build sim/build --target ui_check
//   (cd sim/build && ./ui_check)
#include <lvgl.h>
#include <malloc.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "Arduino.h"
#include "LittleFS.h"
#include "WiFi.h"
#include "check.h"
#include "sim_lvgl_bridge.h"

#include "../src/config.h"
#include "../src/net/icon_store.h"
#include "../src/net/quote_store.h"
#include "../src/net/wifi_mgr.h"
#include "../src/settings/settings_store.h"
#include "../src/ui/detail_screen.h"
#include "../src/ui/list_screen.h"
#include "../src/ui/settings_screen.h"
#include "../src/ui/wifi_setup_screen.h"

namespace sim_wifi {
extern wifi_mgr::StaStatus status;
}

namespace {

QuoteStore    g_store;
SettingsStore g_settings;

// Lets `ms` pass on the simulated clock, at the pace of the firmware's UI task.
void run(int ms) {
  for (int t = 0; t < ms; t += 10) {
    sim_skip(10);
    if (t % 250 == 0) {
      list_screen::tick();
      detail_screen::tick();
      settings_screen::tick();
      wifi_setup_screen::tick();
    }
    sim_bridge::tick();
  }
}

void drag(int x0, int y0, int x1, int y1, int hold_ms) {
  sim_bridge::touch(true, x0, y0);
  run(hold_ms);
  for (int i = 1; i <= 10; ++i) {
    sim_bridge::touch(true, x0 + (x1 - x0) * i / 10, y0 + (y1 - y0) * i / 10);
    run(20);
  }
  sim_bridge::touch(false, x1, y1);
  run(300);
}
void tap(int x, int y, int hold_ms = 60) { drag(x, y, x, y, hold_ms); }

Quote quote(const char* symbol, float last, float change, Session session = Session::Regular) {
  Quote q;
  q.symbol     = symbol;
  q.last       = last;
  q.changePct  = change;
  q.fresh      = true;
  q.session    = session;
  q.closeCount = 5;
  for (int i = 0; i < 5; ++i) q.closes[i] = last * (1 + 0.01f * ((i * 7) % 5));
  return q;
}

void load(const std::vector<const char*>& symbols, float first = 100) {
  std::vector<String> names(symbols.begin(), symbols.end());
  g_store.setSymbols(names);
  for (const char* s : symbols) g_store.setQuote(quote(s, first++, 1.5f));
  g_store.quotesDone(std::time(nullptr));
  run(300);
}

History answer(const HistoryRequest& r, int points = 20) {
  History h;
  h.symbol = r.symbol;
  h.range  = r.range;
  h.gen    = r.gen;
  h.count  = points;
  for (int i = 0; i < points; ++i) {
    h.closes[i] = 100 + i % 7;
    h.times[i]  = 1798300000 + i * 3600;
  }
  return h;
}

// The request a touch led to, as "AAPL 1d"; empty when there was none.
std::string request(HistoryRequest* out = nullptr) {
  HistoryRequest r;
  if (!g_store.takePendingHistory(r)) return "";
  if (out) *out = r;
  return std::string(r.symbol.c_str()) + " " + r.range.c_str();
}

uint32_t picture() { return sim_bridge::checksum(); }

}  // namespace

int main(int, char** argv) {
  // glibc's own reserve of small blocks counts as used memory; without it the
  // leak check below is exact.
  if (!std::getenv("GLIBC_TUNABLES")) {
    setenv("GLIBC_TUNABLES", "glibc.malloc.tcache_count=0:glibc.malloc.mxfast=0", 1);
    execv("/proc/self/exe", argv);
  }
  std::filesystem::remove_all("ui_check_data");
  std::filesystem::create_directories("ui_check_data");
  std::filesystem::current_path("ui_check_data");
  LittleFS.begin();
  g_store.begin();
  g_settings.begin("");
  g_settings.update("key", 60, "");
  icon_store::begin(nullptr);
  sim_bridge::init(sim_bridge::Mode::Headless, cfg::SCREEN_W, cfg::SCREEN_H);
  list_screen::init(&g_store, &g_settings);
  list_screen::show();
  run(300);
  lv_obj_t* const home = lv_screen_active();
  lv_obj_t* const list = lv_obj_get_child(home, 0);
  auto at_home = [&] { return lv_screen_active() == home; };
  constexpr int ROW[] = {51, 105, 159, 213};   // middle of the four visible rows

  // ---- The list
  tap(100, 100);
  check("an empty list ignores a tap", at_home() && request().empty());
  load({"AAPL", "MSFT", "NVDA", "TSLA"});
  for (int i = 0; i < 4; ++i) {
    const char* names[] = {"AAPL 1d", "MSFT 1d", "NVDA 1d", "TSLA 1d"};
    tap(100, ROW[i]);
    check(std::string("a tap on row ") + std::to_string(i + 1) + " opens its chart",
          !at_home() && request() == names[i]);
    tap(293, 23);
    check("the arrow leads back", at_home());
  }

  tap(100, ROW[2], 700);
  check("a long press makes NVDA a favourite", g_settings.isFavourite("NVDA"));
  check("and does not open its chart", at_home() && request().empty());
  tap(100, ROW[0]);
  check("favourites come first", request() == "NVDA 1d");
  tap(293, 23);
  tap(100, ROW[0], 700);
  check("a second long press takes it back", !g_settings.isFavourite("NVDA"));
  check("four stocks do not scroll", lv_obj_get_scroll_bottom(list) <= 0);
  run(60000);
  check("nor by themselves", lv_obj_get_scroll_y(list) == 0);

  load({"A1", "A2", "A3", "A4", "A5", "A6", "A7"});
  drag(100, 200, 100, 92, 60);
  run(1000);
  check("seven stocks scroll by a drag", at_home() && lv_obj_get_scroll_y(list) > 60);
  lv_obj_scroll_to_y(list, 108, LV_ANIM_OFF);
  run(50);
  tap(100, ROW[0]);
  check("a tap finds the right row when scrolled", request() == "A3 1d");
  tap(293, 23);
  run(14000);
  check("no scrolling for 15 s after a touch", lv_obj_get_scroll_y(list) == 108);
  run(9000);
  check("then by itself", lv_obj_get_scroll_y(list) != 108);
  bool at_end = false, back = false;
  for (int i = 0; i < 40 && !back; ++i) {
    run(1000);
    if (lv_obj_get_scroll_bottom(list) <= 0) at_end = true;
    if (at_end && lv_obj_get_scroll_y(list) == 0) back = true;
  }
  check("down to the last stock and back to the first", at_end && back);
  lv_obj_scroll_to_y(list, 174, LV_ANIM_OFF);
  load({"A1", "A2", "A3", "A4", "A5"});
  check("fewer stocks: no empty space below", lv_obj_get_scroll_bottom(list) >= 0);

  // ---- The chart
  load({"AAPL", "MSFT"});
  tap(100, ROW[1]);
  HistoryRequest r, late;
  check("the chart asks for 1D", request(&r) == "MSFT 1d");
  g_store.setHistory(answer(r));
  run(300);
  const uint32_t day = picture();
  const char* ranges[] = {"1d", "1w", "1mo", "6mo", "1y", "5y", "max"};
  for (int i = 1; i < 7; ++i) {
    tap(28 + 44 * i, 59);
    const bool ok = request(&r) == std::string("MSFT ") + ranges[i];
    check(std::string("range button ") + ranges[i], ok);
    g_store.setHistory(answer(r));
    run(300);
  }
  tap(28 + 44 * 6, 59);
  check("the range that is shown is not loaded again", request().empty());
  tap(49, 40);
  check("a touch just above a button counts", request(&late) == "MSFT 1d");
  tap(28 + 44, 59);
  check("another range before the first one arrived", request(&r) == "MSFT 1w");
  const uint32_t spinning = picture();
  g_store.setHistory(answer(late));
  run(10);
  g_store.failHistory(r.gen);
  run(300);
  const uint32_t failed = picture();
  check("a late answer is dropped, a failure is shown", failed != spinning && failed != day);
  tap(28 + 44, 59);
  check("a failed range can be tried again", request(&r) == "MSFT 1w");
  g_store.setHistory(answer(r));
  run(300);
  const uint32_t week = picture();
  g_store.setQuote(quote("MSFT", 101, 1.5f));
  g_store.quotesDone(std::time(nullptr));
  run(300);
  check("new prices load the shown range again", request(&r) == "MSFT 1w");
  check("without touching the picture", picture() == week);
  g_store.failHistory(r.gen);
  run(300);
  check("and a failure then keeps the chart", picture() == week);
  tap(150, 150);
  check("a tap on the chart does nothing", !at_home() && request().empty());
  tap(293, 23);
  check("back to the list", at_home());

  // ---- Bar, settings, questions
  tap(300, 11);
  check("the gear opens the settings", !at_home());
  tap(200, 215);
  check("nothing under the finger there", lv_obj_get_child_count(lv_layer_top()) == 0);
  g_settings.setWebPassword("secret");
  run(1500);
  tap(200, 215);
  check("with a password: a button that asks first",
        lv_obj_get_child_count(lv_layer_top()) == 1 && g_settings.webPassword().length() > 0);
  tap(98, 164);
  check("Cancel keeps the password",
        lv_obj_get_child_count(lv_layer_top()) == 0 && g_settings.webPassword().length() > 0);
  tap(200, 215);
  tap(222, 164);
  check("Remove removes it",
        lv_obj_get_child_count(lv_layer_top()) == 0 && g_settings.webPassword().length() == 0);
  tap(293, 23);
  check("the arrow leads back from the settings", at_home());
  tap(160, 11);
  check("the middle of the bar does nothing", at_home() && lv_obj_get_child_count(lv_layer_top()) == 0);
  tap(16, 27);
  check("the WiFi sign asks before it resets", lv_obj_get_child_count(lv_layer_top()) == 1);
  tap(100, 215);
  check("a tap beside the question does nothing",
        at_home() && request().empty() && lv_obj_get_child_count(lv_layer_top()) == 1);
  tap(98, 164);
  check("Cancel closes it", at_home() && lv_obj_get_child_count(lv_layer_top()) == 0);

  // ---- Odd values must not break the drawing
  {
    const float odd[] = {0, 1e-9f, 0.0342f, 1, 99999.99f, 1e5f, 742100, 9.9e8f, 3e12f};
    std::vector<const char*> names = {"B0", "B1", "B2", "B3", "B4", "B5", "B6", "B7", "TWELVELETTER"};
    std::vector<String> symbols(names.begin(), names.end());
    g_store.setSymbols(symbols);
    for (int round = 0; round < 4; ++round) {
      for (size_t i = 0; i < names.size(); ++i) {
        Quote q = quote(names[i], odd[(i + round) % 9], round % 2 ? -99.99f : 123456.0f, (Session)(round % 5));
        q.closeCount = (i * 3 + round) % (cfg::SPARKLINE_POINTS + 1);
        q.extPrice   = round == 2 ? odd[i] : NAN;
        q.extChangePct = round == 2 ? NAN : 1;
        g_store.setQuote(q);
      }
      g_settings.setShares("B7", round * 1000);
      g_settings.setShares("B3", round * 0.001f);
      g_store.quotesDone(std::time(nullptr) - round * 100000);
      WiFi.online = round != 1;
      for (int y : {0, 100, 246}) {
        lv_obj_scroll_to_y(list, y, LV_ANIM_OFF);
        run(300);
      }
      tap(100, ROW[round]);
      if (request(&r).empty()) continue;
      for (int n : {2, 3, 60}) {
        History h = answer(r, n);
        for (int i = 0; i < n; ++i) h.closes[i] = odd[1 + (i * round + n) % 8];
        if (round == 1) h.window_open = h.times[0] - 3600, h.window_close = h.times[n - 1] + 7200;
        if (round == 2) h.session_open = h.times[n - 1] + 1, h.session_close = h.session_open + 60;
        if (round == 3) for (int i = 0; i < n; ++i) h.times[i] = 0;
        h.prev_close = round == 2 ? 0 : 1e-9f;
        g_store.setHistory(h);
        run(300);
        g_store.quotesDone(std::time(nullptr));
        run(300);
        request(&r);
      }
      tap(293, 23);
    }
    WiFi.online = true;
    check("odd prices, times and gaps are drawn", at_home());
  }

  // ---- Memory
  load({"AAPL", "MSFT", "NVDA", "TSLA"});
  auto tour = [&] {
    tap(100, ROW[1]);
    if (!request(&r).empty()) g_store.setHistory(answer(r));
    run(300);
    tap(293, 23);
    tap(300, 11);
    tap(293, 23);
    tap(16, 11);
    tap(98, 164);
    load({"AAPL", "MSFT", "NVDA", "TSLA"});
  };
  tour();
  const size_t before = mallinfo2().uordblks;
  constexpr int TOURS = 100;
  for (int i = 0; i < TOURS; ++i) tour();
  const size_t after = mallinfo2().uordblks;
  check("a hundred tours of all screens leave nothing behind", after <= before);
  if (after > before) std::printf("       %zu bytes more\n", after - before);

  // ---- WiFi setup, last: the firmware restarts after it
  wifi_setup_screen::show("CYD-Setup-AB12", "");
  run(300);
  const uint32_t waiting = picture();
  sim_wifi::status = wifi_mgr::StaStatus::Failed;
  run(300);
  check("the setup screen shows a failed try", !at_home() && picture() != waiting);
  sim_wifi::status = wifi_mgr::StaStatus::Connecting;
  run(300);
  const uint32_t connecting = picture();
  run(300);
  check("moving dots while it connects", picture() != connecting);
  list_screen::show();
  run(300);
  check("then the list", at_home());

  return checked();
}
