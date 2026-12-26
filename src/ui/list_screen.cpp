#include "list_screen.h"

#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "../config.h"
#include "../net/quote_store.h"
#include "../power/battery.h"
#include "../settings/settings_store.h"
#include "../util/area_fill.h"
#include "../util/interpolate.h"
#include "detail_screen.h"
#include "logos.h"
#include "settings_screen.h"
#include "styles.h"

namespace {

constexpr uint16_t STATUS_H     = 22;
constexpr uint16_t ROW_H        = 50;   // 4 * 50 + 3 * 4 = 212 px <= 218
constexpr uint16_t ROW_GAP      = 4;
constexpr uint16_t LOGO_SIZE    = 38;
constexpr uint16_t SPARK_W      = 96;
constexpr uint16_t SPARK_H      = 28;
constexpr uint16_t VISIBLE_ROWS = (cfg::SCREEN_H - STATUS_H) / (ROW_H + ROW_GAP);
// PCHIP smoothing factor for the sparkline. Smaller than the detail
// chart's factor (=5) because the row's plot area is only ~94 px wide;
// finer interpolation has nothing to render into.
constexpr int      SPARK_FACTOR  = 3;
constexpr int      SPARK_MAX_OUT =
    (cfg::SPARKLINE_POINTS - 1) * SPARK_FACTOR + 1;

QuoteStore*    g_store    = nullptr;
SettingsStore* g_settings = nullptr;

lv_obj_t*  g_scr        = nullptr;
lv_obj_t*  g_list       = nullptr;
lv_obj_t*  g_bar        = nullptr;
lv_obj_t*  g_wifi_icon  = nullptr;
lv_obj_t*  g_title      = nullptr;
// Session badge next to the title: an amber disc; at night a bar-colored
// mask disc carves it into a crescent, in the open session the bare disc
// reads as a sun. Hidden while the session is Unknown.
lv_obj_t*  g_sun_icon   = nullptr;
lv_obj_t*  g_sun_mask   = nullptr;
lv_obj_t*  g_updated    = nullptr;
lv_obj_t*  g_gear       = nullptr;
lv_obj_t*  g_battery    = nullptr;   // hidden unless the monitor is on
lv_timer_t* g_rot_timer = nullptr;

// Diameter of the status-bar sun/moon session badge, in px.
constexpr lv_coord_t SESSION_ICON_SIZE = 12;

// Regular-session palette vs the purple-tinted "night" palette shown
// outside regular hours (pre-market, after-hours and closed). Day values
// match styles.cpp so the day theme is exactly the original look.
constexpr uint32_t DAY_SCREEN_BG     = 0x0b0f17;
constexpr uint32_t DAY_BAR_BG        = 0x07090d;
constexpr uint32_t DAY_ROW_BG        = 0x16202d;
constexpr uint32_t DAY_ROW_PRESSED   = 0x223349;
constexpr uint32_t NIGHT_SCREEN_BG   = 0x0d0a1e;
constexpr uint32_t NIGHT_BAR_BG      = 0x0a0718;
constexpr uint32_t NIGHT_ROW_BG      = 0x1c1836;
constexpr uint32_t NIGHT_ROW_PRESSED = 0x2b2452;

// Drives the status-bar title + night palette. One symbol speaks for the
// whole (US-equity) watchlist.
Session g_session = Session::Unknown;
bool    g_shortTitle = false;

bool theme_night() {
  return g_session == Session::Pre || g_session == Session::Post ||
         g_session == Session::Closed;
}

lv_color_t row_bg() {
  return lv_color_hex(theme_night() ? NIGHT_ROW_BG : DAY_ROW_BG);
}

lv_color_t row_bg_pressed() {
  return lv_color_hex(theme_night() ? NIGHT_ROW_PRESSED : DAY_ROW_PRESSED);
}

struct Row {
  lv_obj_t* obj;
  lv_obj_t* logo;
  lv_obj_t* sym;
  lv_obj_t* price;
  lv_obj_t* pct;
  lv_obj_t* spark;
  // Sized for the PCHIP-smoothed output, not the raw close count.
  lv_point_precise_t spark_pts[SPARK_MAX_OUT];
  // Snapshot of the spark points in int32 for the polygon-fill helper.
  // Kept in lock-step with spark_pts; the lv_line widget owns the curve
  // and we own the fill underneath.
  int32_t    spark_xs[SPARK_MAX_OUT];
  int32_t    spark_ys[SPARK_MAX_OUT];
  int        spark_n     = 0;
  // Single source of truth for the row's accent colour. Both the lv_line
  // stroke and the area-fill draw event read this field, so they can't
  // drift apart through style-cascade quirks.
  lv_color_t accent      = lv_color_hex(0x8a98ad);
  // logos::signature() result for the logo currently mounted on this row.
  // rebuild_logo only fires when it changes, so embedded/badge rows skip
  // the widget churn every refresh tick.
  uint32_t   logo_sig    = 0;
  // Change-detection state so a refresh with identical data touches no
  // widget at all — every touch invalidates its area and the resulting
  // repaint is visible as flicker on the SPI panel. pct_dir mirrors which
  // style set is on r.pct (0 = muted "—", 1 = up, 2 = down; make_row adds
  // muted, so 0 matches a fresh row). spark_sig fingerprints the closes +
  // direction that produced the current curve (0 = nothing plotted yet).
  uint8_t    pct_dir     = 0;
  uint32_t   spark_sig   = 0;
  String     symbol;
};
std::vector<Row> g_rows;

// LV_EVENT_DRAW_MAIN_BEGIN handler on each sparkline. Draws the area
// gradient (line colour at top → transparent at bottom) before the
// lv_line widget renders the stroke on top.
void spark_fill_cb(lv_event_t* e) {
  if (lv_event_get_code(e) != LV_EVENT_DRAW_MAIN_BEGIN) return;
  lv_obj_t* spark = (lv_obj_t*)lv_event_get_target(e);
  if (!spark) return;
  lv_layer_t* layer = lv_event_get_layer(e);
  if (!layer) return;

  size_t idx = (size_t)(uintptr_t)lv_obj_get_user_data(spark);
  if (idx >= g_rows.size()) return;
  const Row& r = g_rows[idx];
  if (r.spark_n < 2) return;

  lv_area_t coords;
  lv_obj_get_coords(spark, &coords);
  // Bottom of the polygon: just inside the obj's bottom edge so the
  // gradient runs the full sparkline height. SPARK_H - 1 matches what
  // the inclusive lv_area_t expects. Colour comes from the row's
  // `accent` field — same value used for the lv_line stroke, so the
  // fill base colour cannot drift from the line colour.
  util::draw_polyline_fill(layer, r.spark_xs, r.spark_ys, r.spark_n,
                           coords.x1, coords.y1,
                           SPARK_H - 1, r.accent, LV_OPA_50);
}

// The tapped symbol, copied out of the row's heap string at click time. The
// click handler cannot pass the row's own pointer through lv_async_call: a
// rebuild_rows between the tap and the async dispatch frees it (on_row_delete
// runs on obj destruction), and the async would then read freed memory.
char g_pending_open_sym[13] = {0};

void open_detail_async(void*) {
  if (!g_pending_open_sym[0]) return;
  detail_screen::show(g_store, g_pending_open_sym);
}

// Set by the long-press handler — tick() picks this up and triggers the
// reorder rebuild. We don't clean the list from inside the event handler
// because LVGL would use-after-free the obj on dispatch return.
bool g_favourites_dirty = false;

void on_row_click(lv_event_t* e) {
  const char* sym = static_cast<const char*>(lv_event_get_user_data(e));
  if (!sym) return;
  snprintf(g_pending_open_sym, sizeof(g_pending_open_sym), "%s", sym);
  lv_async_call(open_detail_async, nullptr);
}

void on_row_long_press(lv_event_t* e) {
  const char* sym = static_cast<const char*>(lv_event_get_user_data(e));
  if (!sym || !g_settings) return;
  g_settings->toggleFavourite(sym);
  g_favourites_dirty = true;
  // Ignore the rest of this touch, so letting go does not also open the chart.
  // (A "swallow the next click" flag used to do this, but the reorder deletes
  // the row under the finger, so the flag survived and ate the next real tap.)
  if (lv_indev_t* touch = lv_indev_active()) lv_indev_wait_release(touch);
}

// The row's heap-allocated symbol string (shared by the click + long-press
// callbacks) is owned by us, not LVGL. Free it when the row obj is destroyed
// (lv_obj_clean / delete on every reorder or symbol-set change) so it doesn't
// leak one string per row on each rebuild.
void on_row_delete(lv_event_t* e) {
  free(lv_event_get_user_data(e));
}

Row make_row(lv_obj_t* parent, const String& symbol) {
  Row r{};
  r.symbol = symbol;

  r.obj = lv_obj_create(parent);
  lv_obj_remove_style_all(r.obj);
  lv_obj_add_style(r.obj, &styles::row, LV_STATE_DEFAULT);
  lv_obj_add_style(r.obj, &styles::row_pressed, LV_STATE_PRESSED);
  // Local bg overrides the shared style so rows built while the night
  // palette is active come up in the right colour (day values are identical
  // to the style's, so this is a no-op during regular hours).
  lv_obj_set_style_bg_color(r.obj, row_bg(), 0);
  lv_obj_set_style_bg_color(r.obj, row_bg_pressed(), LV_STATE_PRESSED);
  lv_obj_set_size(r.obj, cfg::SCREEN_W - 12, ROW_H);
  lv_obj_set_flex_flow(r.obj, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(r.obj, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(r.obj, 6, 0);
  lv_obj_set_scrollbar_mode(r.obj, LV_SCROLLBAR_MODE_OFF);
  lv_obj_clear_flag(r.obj, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(r.obj, LV_OBJ_FLAG_CLICKABLE);

  // Store the signature of what was ACTUALLY mounted (not signature(), which
  // reports what's available): if a runtime decode was deferred and a badge
  // went up instead, the recorded badge sig stays != signature() so rebuild_logo
  // retries on a later refresh rather than assuming the row is up to date.
  r.logo     = logos::make(r.obj, symbol, LOGO_SIZE, &r.logo_sig);
  lv_obj_add_flag(r.logo, LV_OBJ_FLAG_EVENT_BUBBLE);

  lv_obj_t* sym_col = lv_obj_create(r.obj);
  lv_obj_remove_style_all(sym_col);
  lv_obj_set_size(sym_col, 60, ROW_H - 8);
  lv_obj_set_flex_flow(sym_col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(sym_col, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(sym_col, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(sym_col, LV_OBJ_FLAG_EVENT_BUBBLE);

  r.sym = lv_label_create(sym_col);
  lv_obj_add_style(r.sym, &styles::sym_small, 0);
  // "* " prefix marks favourites — Montserrat ships with the ASCII
  // asterisk, no font rebuild needed.
  if (g_settings && g_settings->isFavourite(symbol)) {
    String marked = "* " + symbol;
    lv_label_set_text(r.sym, marked.c_str());
  } else {
    lv_label_set_text(r.sym, symbol.c_str());
  }

  r.spark = lv_line_create(r.obj);
  lv_obj_set_size(r.spark, SPARK_W, SPARK_H);
  lv_obj_set_style_line_width(r.spark, 2, 0);
  lv_obj_set_style_line_rounded(r.spark, true, 0);
  lv_obj_set_style_line_color(r.spark, styles::muted_color(), 0);
  lv_obj_add_flag(r.spark, LV_OBJ_FLAG_EVENT_BUBBLE);
  // Row index baked into user_data so the polygon-fill draw event can
  // look this Row up in g_rows. Wired up after push_back below — the
  // make_row call returns a temp Row, the final address only stabilises
  // once it's in g_rows (which we reserve() so push_back doesn't move).
  lv_obj_add_event_cb(r.spark, spark_fill_cb,
                      LV_EVENT_DRAW_MAIN_BEGIN, nullptr);

  lv_obj_t* price_col = lv_obj_create(r.obj);
  lv_obj_remove_style_all(price_col);
  lv_obj_set_size(price_col, LV_SIZE_CONTENT, ROW_H - 8);
  lv_obj_set_flex_grow(price_col, 1);
  lv_obj_set_flex_flow(price_col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(price_col, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_clear_flag(price_col, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(price_col, LV_OBJ_FLAG_EVENT_BUBBLE);

  r.price = lv_label_create(price_col);
  lv_obj_add_style(r.price, &styles::price, 0);
  lv_label_set_text(r.price, "—");

  r.pct = lv_label_create(price_col);
  lv_obj_add_style(r.pct, &styles::muted, 0);
  lv_label_set_text(r.pct, "—");

  // heapSym lives forever — the obj retains it for the click handler and
  // the long-press handler (both fire on the same row).
  char* heapSym = strdup(symbol.c_str());
  lv_obj_add_event_cb(r.obj, on_row_click,      LV_EVENT_CLICKED,      heapSym);
  lv_obj_add_event_cb(r.obj, on_row_long_press, LV_EVENT_LONG_PRESSED, heapSym);
  lv_obj_add_event_cb(r.obj, on_row_delete,     LV_EVENT_DELETE,       heapSym);
  return r;
}

// True while some row's mounted logo doesn't match the best available source
// (typically a badge standing in for a deferred PNG decode). Drives the
// retry sweep in tick() so a deferred logo heals within seconds instead of
// waiting for the next quote refresh — by then the net task has re-opened
// its TLS session and the decode would be starved all over again.
bool g_logo_retry_pending = false;

// Returns true when the mounted widget now matches what logos::make would
// produce (row settled), false when a retry is still pending.
bool rebuild_logo(Row& r) {
  // No-op when the logo source hasn't changed since the last build —
  // embedded logos always return the same signature and the badge
  // fallback never changes either. Only newly-cached runtime PNGs or
  // a swap between source kinds force the widget recreation.
  uint32_t want = logos::signature(r.symbol);
  if (r.logo && want == r.logo_sig) return true;
  if (r.logo) lv_obj_delete(r.logo);
  // Record what was actually mounted, not `want`: a deferred/failed runtime
  // decode mounts a badge, leaving logo_sig != want so a later pass retries.
  r.logo     = logos::make(r.obj, r.symbol, LOGO_SIZE, &r.logo_sig);
  lv_obj_add_flag(r.logo, LV_OBJ_FLAG_EVENT_BUBBLE);
  lv_obj_move_to_index(r.logo, 0);
  return r.logo_sig == want;
}

// lv_label_set_text invalidates (and so repaints) unconditionally, even
// when the new text is identical — and rebuild_rows runs it for every row
// on every quote refresh. Compare first.
void set_text_if_changed(lv_obj_t* label, const char* txt) {
  if (strcmp(lv_label_get_text(label), txt) != 0) {
    lv_label_set_text(label, txt);
  }
}

void update_spark(Row& r, const std::vector<float>& closes, bool up) {
  // Fingerprint the inputs and bail when the curve wouldn't change: quote
  // refreshes land every ~20 s but sparkline data moves far less often,
  // and the unconditional set_points + invalidate repainted every row's
  // spark area each cycle. up is folded in because it picks r.accent.
  uint32_t sig = 2166136261u;
  for (float v : closes) {
    uint32_t bits;
    memcpy(&bits, &v, sizeof(bits));
    sig = (sig ^ bits) * 16777619u;
  }
  sig = (sig ^ (up ? 1u : 2u)) * 16777619u;
  if (sig == r.spark_sig) return;
  r.spark_sig = sig;

  if (closes.size() < 2) {
    r.spark_n = 0;
    lv_line_set_points(r.spark, r.spark_pts, 0);
    lv_obj_invalidate(r.spark);
    return;
  }
  size_t n_in = closes.size();
  if (n_in > cfg::SPARKLINE_POINTS) n_in = cfg::SPARKLINE_POINTS;
  float lo = closes.back(), hi = closes.back();
  for (size_t i = closes.size() - n_in; i < closes.size(); ++i) {
    if (closes[i] < lo) lo = closes[i];
    if (closes[i] > hi) hi = closes[i];
  }
  float span = hi - lo;
  if (span < 0.0001f) span = 1.0f;

  // PCHIP smooth into a static buffer — same monotone cubic Hermite that
  // the detail chart uses, so the two curves are visually consistent.
  // factor=3 is enough for the ~94 px sparkline plot width.
  int out_n = (int)(n_in - 1) * SPARK_FACTOR + 1;
  if (out_n > SPARK_MAX_OUT) out_n = SPARK_MAX_OUT;
  static float smooth[SPARK_MAX_OUT];
  util::monotone_cubic_interpolate(&closes[closes.size() - n_in], n_in,
                                   smooth, (size_t)out_n, SPARK_FACTOR);

  const lv_coord_t W = SPARK_W - 2;
  const lv_coord_t H = SPARK_H - 4;
  for (int i = 0; i < out_n; ++i) {
    float v = smooth[i];
    float t = (out_n == 1) ? 0.5f : (float)i / (float)(out_n - 1);
    float x = 1.0f + t * (float)W;
    float y = 2.0f + (1.0f - (v - lo) / span) * (float)H;
    r.spark_pts[i].x = (lv_value_precise_t)x;
    r.spark_pts[i].y = (lv_value_precise_t)y;
    r.spark_xs[i] = (int32_t)(x + 0.5f);
    r.spark_ys[i] = (int32_t)(y + 0.5f);
  }
  r.spark_n = out_n;
  // Both the stroke and the area-fill source their colour from r.accent —
  // matches the same accent the +%/-% label arrows use (styles::pct_up /
  // pct_dn via up_color() / dn_color()).
  r.accent = up ? styles::up_color() : styles::dn_color();
  lv_line_set_points(r.spark, r.spark_pts, out_n);
  lv_obj_set_style_line_color(r.spark, r.accent, 0);
  lv_obj_invalidate(r.spark);
}

// Swap the market screen between the day palette and the night palette,
// retitle the status bar for the session and show the sun (open) or
// crescent moon (pre/post/closed). No-op when the session hasn't changed.
// Short titles while the battery readout needs the room.
void set_title() {
  const bool s = g_shortTitle;
  const char* title =
      g_session == Session::Pre       ? (s ? "PRE" : "PREMARKET")
      : g_session == Session::Regular ? (s ? "OPEN" : "MARKET OPEN")
      : g_session == Session::Post    ? (s ? "AFTER" : "AFTER HOURS")
      : g_session == Session::Closed  ? (s ? "CLOSED" : "MARKET CLOSED")
                                      : "MARKETS";
  lv_label_set_text(g_title, title);
  log_i("[ui] session: %s", title);
}

void apply_market_theme(Session session) {
  if (session == g_session) return;
  g_session = session;
  bool night = theme_night();

  lv_color_t screen_bg = lv_color_hex(night ? NIGHT_SCREEN_BG : DAY_SCREEN_BG);
  lv_color_t bar_bg    = lv_color_hex(night ? NIGHT_BAR_BG    : DAY_BAR_BG);
  lv_obj_set_style_bg_color(g_scr,  screen_bg, 0);
  lv_obj_set_style_bg_color(g_list, screen_bg, 0);
  lv_obj_set_style_bg_color(g_bar,  bar_bg, 0);
  for (auto& r : g_rows) {
    lv_obj_set_style_bg_color(r.obj, row_bg(), 0);
    lv_obj_set_style_bg_color(r.obj, row_bg_pressed(), LV_STATE_PRESSED);
  }

  set_title();

  if (session == Session::Unknown) {
    lv_obj_add_flag(g_sun_icon, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_remove_flag(g_sun_icon, LV_OBJ_FLAG_HIDDEN);
  if (night) {
    // The mask disc matches the bar so the amber disc reads as a crescent.
    lv_obj_set_style_bg_color(g_sun_mask, bar_bg, 0);
    lv_obj_remove_flag(g_sun_mask, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(g_sun_mask, LV_OBJ_FLAG_HIDDEN);
  }
}

void rebuild_rows(const std::vector<Quote>& quotes_in) {
  // Session comes from the first fresh symbol that reported one; apply
  // before any row work so rows (re)built below pick up the right palette.
  Session session = Session::Unknown;
  for (const auto& q : quotes_in) {
    if (!q.fresh || q.session == Session::Unknown) continue;
    session = q.session;
    break;
  }
  apply_market_theme(session);

  // Stable-partition favourites to the front, preserving relative order in
  // both halves so the rest of the list stays in its natural API order.
  std::vector<Quote> quotes;
  quotes.reserve(quotes_in.size());
  if (g_settings) {
    for (const auto& q : quotes_in) {
      if (g_settings->isFavourite(q.symbol)) quotes.push_back(q);
    }
    for (const auto& q : quotes_in) {
      if (!g_settings->isFavourite(q.symbol)) quotes.push_back(q);
    }
  } else {
    quotes = quotes_in;
  }

  bool same = quotes.size() == g_rows.size();
  for (size_t i = 0; same && i < quotes.size(); ++i) {
    if (quotes[i].symbol != g_rows[i].symbol) same = false;
  }
  if (!same) {
    lv_obj_clean(g_list);
    g_rows.clear();
    // Prune (don't clear) so decoded logos survive the rebuild — including
    // the boot-time prewarmed ones the very first build mounts. A blanket
    // clear forced mid-run re-decodes, which rarely find the ~45 KB
    // contiguous block they need once TLS is up.
    {
      std::vector<String> keep;
      keep.reserve(quotes.size());
      for (const auto& q : quotes) keep.push_back(q.symbol);
      logos::pruneRuntimeCache(keep);
    }
    g_rows.reserve(quotes.size());
    for (const auto& q : quotes) g_rows.push_back(make_row(g_list, q.symbol));
    // Bake the row index into each sparkline's user_data now that the
    // Row's address is stable (g_rows was reserve()'d above, so push_back
    // doesn't relocate). spark_fill_cb uses this to look up the row.
    for (size_t i = 0; i < g_rows.size(); ++i) {
      lv_obj_set_user_data(g_rows[i].spark, (void*)(uintptr_t)i);
    }
    // make_row may have mounted badges for deferred decodes; let the first
    // retry sweep verify (it clears the flag once every row settles).
    g_logo_retry_pending = true;
  } else {
    // A quote refresh can download a missing runtime logo into LittleFS
    // without changing the symbol list. Rebuild just the logo widget so a
    // row that started as a badge can switch to /logos/<SYMBOL>.png.
    g_logo_retry_pending = false;
    for (auto& r : g_rows) {
      if (!rebuild_logo(r)) g_logo_retry_pending = true;
    }
  }
  for (size_t i = 0; i < quotes.size(); ++i) {
    const auto& q = quotes[i];
    Row& r = g_rows[i];
    if (!q.fresh) {
      set_text_if_changed(r.price, "—");
      set_text_if_changed(r.pct, "—");
      if (r.pct_dir != 0) {
        r.pct_dir = 0;
        lv_obj_remove_style(r.pct, &styles::pct_up, 0);
        lv_obj_remove_style(r.pct, &styles::pct_dn, 0);
        lv_obj_add_style(r.pct, &styles::muted, 0);
      }
      if (r.spark_n != 0) {
        r.spark_n   = 0;
        r.spark_sig = 0;
        lv_line_set_points(r.spark, r.spark_pts, 0);
        lv_obj_invalidate(r.spark);
      }
      continue;
    }
    // During extended hours the row headlines the pre/post-market print (the
    // way Revolut does). The session is signalled globally — status-bar
    // title, crescent and night palette — rather than per row, since the
    // whole US-equity watchlist shares it. Falls back to the regular
    // last/change when no extended price is available.
    bool  ext      = q.extended();
    float showPrice = ext ? q.extPrice     : q.last;
    float showPct   = ext ? q.extChangePct : q.changePct;
    if (isnan(showPct)) showPct = 0.0f;
    bool  up        = showPct >= 0;

    char buf[24];
    snprintf(buf, sizeof(buf), "%.2f", showPrice);
    set_text_if_changed(r.price, buf);
    snprintf(buf, sizeof(buf), "%s %+.2f%%",
             up ? LV_SYMBOL_UP : LV_SYMBOL_DOWN, showPct);
    set_text_if_changed(r.pct, buf);

    uint8_t dir = up ? 1 : 2;
    if (r.pct_dir != dir) {
      r.pct_dir = dir;
      lv_obj_remove_style(r.pct, &styles::muted, 0);
      lv_obj_remove_style(r.pct, &styles::pct_up, 0);
      lv_obj_remove_style(r.pct, &styles::pct_dn, 0);
      lv_obj_add_style(r.pct, up ? &styles::pct_up : &styles::pct_dn, 0);
    }
    update_spark(r, q.sparkline, up);
  }
}

void refresh_wifi() {
  // Runs on every 250 ms UI tick via update_status — rewriting the glyph
  // each time invalidated the status bar four times a second. Only touch
  // the label when the link state actually flips.
  static int8_t shown = -1;
  int8_t up = (WiFi.status() == WL_CONNECTED) ? 1 : 0;
  if (up == shown) return;
  shown = up;
  if (up) {
    // Just the signal glyph when connected — the dBm number was noise.
    lv_label_set_text(g_wifi_icon, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_color(g_wifi_icon, styles::up_color(), 0);
  } else {
    lv_label_set_text(g_wifi_icon, LV_SYMBOL_CLOSE " no link");
    lv_obj_set_style_text_color(g_wifi_icon, styles::dn_color(), 0);
  }
}

// Battery icon and rough percent. "?" means no reading (wire not connected).
void update_battery() {
  const PowerSettings p = g_settings ? g_settings->power() : PowerSettings();
  static String shown;
  if (p.battery != g_shortTitle) {
    g_shortTitle = p.battery;
    set_title();
  }
  char buf[24] = "";
  lv_color_t color = styles::muted_color();
  if (p.battery) {
    const battery::State b = battery::state(p.batteryCal);
    if (!b.valid) {
      snprintf(buf, sizeof(buf), LV_SYMBOL_BATTERY_EMPTY " ?");
      color = lv_color_hex(0xfbbf24);
    } else {
      const char* icon = b.percent > 80   ? LV_SYMBOL_BATTERY_FULL
                         : b.percent > 55 ? LV_SYMBOL_BATTERY_3
                         : b.percent > 30 ? LV_SYMBOL_BATTERY_2
                         : b.low          ? LV_SYMBOL_WARNING
                                          : LV_SYMBOL_BATTERY_1;
      // "~": the percent is estimated from the voltage.
      snprintf(buf, sizeof(buf), "%s ~%d%%", icon, b.percent);
      if (b.low) color = styles::dn_color();
    }
  }
  if (shown == buf) return;
  shown = buf;
  lv_label_set_text(g_battery, buf);
  lv_obj_set_style_text_color(g_battery, color, 0);
  if (*buf) lv_obj_clear_flag(g_battery, LV_OBJ_FLAG_HIDDEN);
  else      lv_obj_add_flag(g_battery, LV_OBJ_FLAG_HIDDEN);
}

// Right side of the bar: portfolio total + day P/L when shares are
// configured — holdings valued at the extended-hours-aware price against
// the previous close backed out of the regular quote, so the day P/L
// naturally includes any extended-hours move. When refreshes stop landing
// (2 intervals + 5 s slack) an amber "stale Ns" warning takes the slot.
// With no holdings the slot keeps the last-update HH:MM:SS clock.
void update_status(time_t lastUpdate, const std::vector<Quote>& quotes) {
  refresh_wifi();
  update_battery();

  char buf[32];
  lv_color_t color = styles::muted_color();
  time_t now = time(nullptr);
  // Epoch sanity: before NTP sync both clocks sit near 1970; after a
  // mid-run sync `now` jumps ahead of a pre-sync lastUpdate. Only trust
  // the stale math when both stamps are post-2001.
  bool clock_sane = lastUpdate > 1000000000 && now > 1000000000;
  long age = clock_sane ? (long)(now - lastUpdate) : 0;
  uint32_t refresh_s = g_settings ? g_settings->refreshSeconds() : 60;

  if (lastUpdate == 0) {
    String why = g_store ? g_store->problem() : String();
    snprintf(buf, sizeof(buf), "%s", why.length() ? why.c_str() : "—");
    if (why.length()) color = lv_color_hex(0xfbbf24);
  } else if (clock_sane && age > (long)(refresh_s * 2 + 5)) {
    snprintf(buf, sizeof(buf), "stale %lds", age);
    color = lv_color_hex(0xfbbf24);
  } else {
    float total = 0.0f;
    float prev  = 0.0f;   // holdings valued at previous close
    bool  any   = false;
    for (const auto& q : quotes) {
      if (!q.fresh) continue;
      float qty = g_settings ? g_settings->shares(q.symbol) : 0.0f;
      if (qty <= 0.0f) continue;
      float shown = q.extended() ? q.extPrice : q.last;
      // Previous close backed out of the regular-session quote.
      float prev_close = (!isnan(q.changePct) && q.changePct > -100.0f)
                             ? q.last / (1.0f + q.changePct / 100.0f)
                             : q.last;
      total += qty * shown;
      prev  += qty * prev_close;
      any = true;
    }
    if (any && prev > 0.0f) {
      float day_pl = (total - prev) / prev * 100.0f;
      // Whole dollars keep the status bar narrow even for large totals; with
      // the battery shown too, six digits no longer fit.
      const bool thousands = g_shortTitle && total >= 100000.0f;
      snprintf(buf, sizeof(buf), "$%lu%s %s%.2f%%",
               (unsigned long)((thousands ? total / 1000.0f : total) + 0.5f),
               thousands ? "k" : "",
               day_pl >= 0.0f ? LV_SYMBOL_UP : LV_SYMBOL_DOWN,
               fabsf(day_pl));
      color = day_pl >= 0.0f ? styles::up_color() : styles::dn_color();
    } else {
      struct tm t;
      localtime_r(&lastUpdate, &t);
      snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
               t.tm_hour, t.tm_min, t.tm_sec);
    }
  }

  // Called every tick (the stale countdown needs it) — skip the label
  // write, and the repaint it forces, when nothing changed.
  static String prevText;
  if (prevText != buf) {
    prevText = buf;
    lv_label_set_text(g_updated, buf);
    lv_obj_set_style_text_color(g_updated, color, 0);
  }
}

void on_gear_click(lv_event_t*) {
  settings_screen::show();
}

void on_wifi_reset_confirm(lv_event_t* e) {
  SettingsStore* s = static_cast<SettingsStore*>(lv_event_get_user_data(e));
  if (s) s->setWifi("", "");
  delay(150);          // give LittleFS time to flush
  ESP.restart();
}

void on_wifi_reset_cancel(lv_event_t* e) {
  auto* btn  = static_cast<lv_obj_t*>(lv_event_get_target(e));
  auto* mbox = lv_obj_get_parent(lv_obj_get_parent(btn));   // btn -> footer -> mbox
  lv_msgbox_close(mbox);
}

void on_wifi_click(lv_event_t* e) {
  SettingsStore* s = static_cast<SettingsStore*>(lv_event_get_user_data(e));
  lv_obj_t* mbox = lv_msgbox_create(nullptr);
  lv_msgbox_add_title(mbox, "Reset WiFi");
  lv_msgbox_add_text(mbox,
      "Forget the saved network and reboot into setup mode (QR code)?");
  lv_obj_t* cancel = lv_msgbox_add_footer_button(mbox, "Cancel");
  lv_obj_add_event_cb(cancel, on_wifi_reset_cancel, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* reset = lv_msgbox_add_footer_button(mbox, "Reset");
  lv_obj_add_event_cb(reset, on_wifi_reset_confirm, LV_EVENT_CLICKED, s);
}

void rotate_cb(lv_timer_t*) {
  if (g_rows.size() <= VISIBLE_ROWS) return;
  lv_coord_t y = lv_obj_get_scroll_y(g_list);
  lv_coord_t max = lv_obj_get_scroll_bottom(g_list) + y;
  lv_coord_t next = y + (ROW_H + ROW_GAP);
  if (next >= max) next = 0;
  lv_obj_scroll_to_y(g_list, next, LV_ANIM_ON);
}

}  // namespace

namespace list_screen {

void build(QuoteStore* store, SettingsStore* settings) {
  g_store    = store;
  g_settings = settings;
  g_scr = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(g_scr, styles::bg_color(), 0);
  lv_obj_set_style_bg_opa(g_scr, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_all(g_scr, 0, 0);
  lv_obj_clear_flag(g_scr, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t* bar = lv_obj_create(g_scr);
  g_bar = bar;
  lv_obj_remove_style_all(bar);
  lv_obj_add_style(bar, &styles::status_bar, 0);
  lv_obj_set_size(bar, cfg::SCREEN_W, STATUS_H);
  lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(bar, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  g_wifi_icon = lv_label_create(bar);
  lv_obj_add_style(g_wifi_icon, &styles::status_text, 0);
  lv_label_set_text(g_wifi_icon, LV_SYMBOL_CLOSE " no link");
  lv_obj_set_style_text_color(g_wifi_icon, styles::dn_color(), 0);
  // Tap to forget WiFi + reboot into setup-AP (QR onboarding).
  lv_obj_set_style_pad_hor(g_wifi_icon, 6, 0);
  lv_obj_set_style_pad_ver(g_wifi_icon, 2, 0);
  lv_obj_add_flag(g_wifi_icon, LV_OBJ_FLAG_CLICKABLE);
  // Expand the hit-box well beyond the small label so the tap is reachable
  // on a 320x240 panel — touch precision is poor and the status bar is 22 px.
  lv_obj_set_ext_click_area(g_wifi_icon, 14);
  lv_obj_add_event_cb(g_wifi_icon, on_wifi_click, LV_EVENT_CLICKED, g_settings);

  // Center slot: [sun/moon badge][session title] packed together in a
  // little flex box so they travel as one unit inside the bar's
  // space-between layout.
  lv_obj_t* title_box = lv_obj_create(bar);
  lv_obj_remove_style_all(title_box);
  lv_obj_set_size(title_box, LV_SIZE_CONTENT, STATUS_H - 4);
  lv_obj_set_flex_flow(title_box, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(title_box, LV_FLEX_ALIGN_CENTER,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(title_box, 6, 0);
  lv_obj_clear_flag(title_box, LV_OBJ_FLAG_SCROLLABLE);

  // Amber disc; the mask disc (bar-colored, offset up-and-right) carves it
  // into a crescent at night, and stays hidden in the open session so the
  // bare disc reads as a sun. Both hidden until the API reports a session.
  g_sun_icon = lv_obj_create(title_box);
  lv_obj_remove_style_all(g_sun_icon);
  lv_obj_set_size(g_sun_icon, SESSION_ICON_SIZE, SESSION_ICON_SIZE);
  lv_obj_clear_flag(g_sun_icon, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(g_sun_icon, LV_OBJ_FLAG_HIDDEN);

  lv_obj_t* sun_disc = lv_obj_create(g_sun_icon);
  lv_obj_remove_style_all(sun_disc);
  lv_obj_set_size(sun_disc, SESSION_ICON_SIZE, SESSION_ICON_SIZE);
  lv_obj_set_style_radius(sun_disc, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(sun_disc, lv_color_hex(0xfbbf24), 0);
  lv_obj_set_style_bg_opa(sun_disc, LV_OPA_COVER, 0);
  lv_obj_align(sun_disc, LV_ALIGN_CENTER, 0, 0);

  g_sun_mask = lv_obj_create(g_sun_icon);
  lv_obj_remove_style_all(g_sun_mask);
  lv_obj_set_size(g_sun_mask, SESSION_ICON_SIZE, SESSION_ICON_SIZE);
  lv_obj_set_style_radius(g_sun_mask, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(g_sun_mask, lv_color_hex(NIGHT_BAR_BG), 0);
  lv_obj_set_style_bg_opa(g_sun_mask, LV_OPA_COVER, 0);
  lv_obj_align(g_sun_mask, LV_ALIGN_CENTER, 4, -3);
  lv_obj_add_flag(g_sun_mask, LV_OBJ_FLAG_HIDDEN);

  g_title = lv_label_create(title_box);
  lv_obj_add_style(g_title, &styles::status_text, 0);
  lv_label_set_text(g_title, "MARKETS");

  g_updated = lv_label_create(bar);
  lv_obj_add_style(g_updated, &styles::status_text, 0);
  lv_label_set_text(g_updated, "—");

  g_battery = lv_label_create(bar);
  lv_obj_add_style(g_battery, &styles::status_text, 0);
  lv_label_set_text(g_battery, "");
  lv_obj_add_flag(g_battery, LV_OBJ_FLAG_HIDDEN);

  g_gear = lv_label_create(bar);
  lv_obj_add_style(g_gear, &styles::status_text, 0);
  lv_label_set_text(g_gear, LV_SYMBOL_SETTINGS);
  lv_obj_set_style_pad_hor(g_gear, 6, 0);
  lv_obj_set_style_pad_ver(g_gear, 2, 0);
  lv_obj_add_flag(g_gear, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(g_gear, 14);
  lv_obj_add_event_cb(g_gear, on_gear_click, LV_EVENT_CLICKED, nullptr);

  g_list = lv_obj_create(g_scr);
  lv_obj_remove_style_all(g_list);
  lv_obj_set_size(g_list, cfg::SCREEN_W, cfg::SCREEN_H - STATUS_H);
  lv_obj_align(g_list, LV_ALIGN_TOP_MID, 0, STATUS_H);
  lv_obj_set_flex_flow(g_list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(g_list, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(g_list, ROW_GAP, 0);
  lv_obj_set_style_pad_ver(g_list, ROW_GAP, 0);
  lv_obj_set_style_bg_color(g_list, styles::bg_color(), 0);
  lv_obj_set_style_bg_opa(g_list, LV_OPA_COVER, 0);
  lv_obj_set_scroll_dir(g_list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(g_list, LV_SCROLLBAR_MODE_OFF);

  g_rot_timer = lv_timer_create(rotate_cb, 4000, nullptr);
}

lv_obj_t* screen() { return g_scr; }

void releaseRows() {
  if (!g_list || g_rows.empty()) return;
  lv_obj_clean(g_list);
  g_rows.clear();
  // Leaving g_rows empty is what re-arms tick(): its rebuild condition
  // compares g_rows.size() against the quote count, so the next pass with
  // detail inactive rebuilds automatically. The decoded-logo cache is
  // untouched, so the rebuild remounts icons without re-decoding.
  log_i("[ui] list rows freed: heap free=%u largest=%u",
        (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
}

void tick() {
  if (!g_store) return;
  // Nothing here is visible while the detail view is on top, and rebuild_rows
  // deletes and recreates every row widget on each quote refresh. Doing that
  // underneath the detail screen was pure allocator churn at exactly the
  // moment heap is tightest (detail tree resident + a history fetch's TLS
  // handshake in flight). Skip it; `lastSeen` stays put, so returning to the
  // list rebuilds once with the latest quotes.
  if (detail_screen::active()) return;
  static uint32_t lastSeen    = 0;
  static uint32_t lastStatus  = 0;
  static bool     rowsMissing = true;
  uint32_t rev = g_store->revision();
  if (g_favourites_dirty) {
    // Wipe rows so the next rebuild_rows call rebuilds in the new order.
    // The symbol set is the same — just the partition order changed — so
    // keep the decoded-logo cache; the rebuilt rows remount from it.
    lv_obj_clean(g_list);
    g_rows.clear();
    g_favourites_dirty = false;
    rowsMissing = true;
  }
  if (g_rows.empty()) rowsMissing = true;   // releaseRows() while detail was up
  // The snapshot copies every quote with its sparkline, dozens of small heap
  // blocks. Take it for new data, and once a second for the status bar (stale
  // counter, WiFi glyph, holdings), not on every 250 ms tick.
  bool newData = rev != lastSeen || rowsMissing;
  if (newData || millis() - lastStatus >= 1000) {
    lastStatus = millis();
    auto quotes = g_store->snapshot();
    if (newData) {
      rebuild_rows(quotes);
      lastSeen = rev;
      rowsMissing = false;
    }
    update_status(g_store->lastUpdate(), quotes);
  }

  // Retry sweep for logos whose decode was deferred under heap pressure.
  // When that happens the net task drops its TLS session (see netTask), so
  // the contiguous block recovers within a second or two — retry here rather
  // than waiting a whole refresh cycle, by which point the next fetch has
  // re-opened TLS and the decode would be starved again. rebuild_logo is a
  // cheap signature probe per row when nothing changed.
  static uint32_t lastLogoRetry = 0;
  if (g_logo_retry_pending && millis() - lastLogoRetry > 3000) {
    lastLogoRetry = millis();
    bool pending = false;
    for (auto& r : g_rows) {
      if (!rebuild_logo(r)) pending = true;
    }
    g_logo_retry_pending = pending;
  }
}

}  // namespace list_screen
