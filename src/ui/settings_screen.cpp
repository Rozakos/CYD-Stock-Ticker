#include "settings_screen.h"

#include <Arduino.h>
#include <WiFi.h>
#include <lvgl.h>

#include "../config.h"
#include "../settings/settings_store.h"
#include "list_screen.h"
#include "styles.h"

namespace {

SettingsStore* g_settings = nullptr;
bool g_active = false;

lv_obj_t* g_scr     = nullptr;
lv_obj_t* g_ssid    = nullptr;
lv_obj_t* g_ip      = nullptr;
lv_obj_t* g_rssi    = nullptr;
lv_obj_t* g_refresh = nullptr;
lv_obj_t* g_syms    = nullptr;
lv_obj_t* g_key     = nullptr;
lv_obj_t* g_url     = nullptr;
lv_obj_t* g_nopw    = nullptr;   // "Remove password", only when one is set

void on_back(lv_event_t*) {
  g_active = false;
  lv_screen_load(list_screen::screen());
}

// The way back in after a forgotten web password: it needs the device in hand.
void on_remove_confirm(lv_event_t* e) {
  auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
  if (g_settings) g_settings->setWebPassword("");
  lv_obj_add_flag(g_nopw, LV_OBJ_FLAG_HIDDEN);
  lv_msgbox_close_async(lv_obj_get_parent(lv_obj_get_parent(btn)));
}

void on_remove_cancel(lv_event_t* e) {
  auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
  lv_msgbox_close_async(lv_obj_get_parent(lv_obj_get_parent(btn)));
}

void on_remove_click(lv_event_t*) {
  lv_obj_t* mbox = lv_msgbox_create(nullptr);
  lv_msgbox_add_title(mbox, "Web password");
  lv_msgbox_add_text(mbox, "Remove the password of the web settings page?");
  lv_obj_t* cancel = lv_msgbox_add_footer_button(mbox, "Cancel");
  lv_obj_add_event_cb(cancel, on_remove_cancel, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* remove = lv_msgbox_add_footer_button(mbox, "Remove");
  lv_obj_add_event_cb(remove, on_remove_confirm, LV_EVENT_CLICKED, nullptr);
}

// Caption/value row laid out as: [caption muted, fixed width] [value]
lv_obj_t* add_kv(lv_obj_t* parent, const char* caption) {
  lv_obj_t* row = lv_obj_create(parent);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 8, 0);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(row, LV_OBJ_FLAG_EVENT_BUBBLE);

  lv_obj_t* cap = lv_label_create(row);
  lv_obj_add_style(cap, &styles::muted, 0);
  lv_obj_set_width(cap, 64);
  lv_label_set_text(cap, caption);

  lv_obj_t* val = lv_label_create(row);
  lv_obj_add_style(val, &styles::price, 0);
  lv_obj_set_flex_grow(val, 1);
  lv_label_set_long_mode(val, LV_LABEL_LONG_DOT);
  lv_label_set_text(val, "—");
  return val;
}

void build_once() {
  if (g_scr) return;
  g_scr = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(g_scr, styles::bg_color(), 0);
  lv_obj_set_style_bg_opa(g_scr, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_all(g_scr, 8, 0);
  // Flex column so header / cards / URL stack naturally without absolute
  // positioning — prior layout overflowed when the symbols row wrapped.
  lv_obj_set_flex_flow(g_scr, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(g_scr, 6, 0);
  lv_obj_clear_flag(g_scr, LV_OBJ_FLAG_SCROLLABLE);
  // No whole-screen tap-to-return — use the explicit back button below, the
  // same as the stock detail screen.

  // Header
  lv_obj_t* header = lv_obj_create(g_scr);
  lv_obj_remove_style_all(header);
  lv_obj_set_size(header, LV_PCT(100), 24);
  lv_obj_set_flex_flow(header, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(header, LV_FLEX_ALIGN_SPACE_BETWEEN,
                        LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_clear_flag(header, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(header, LV_OBJ_FLAG_EVENT_BUBBLE);

  lv_obj_t* title = lv_label_create(header);
  lv_obj_add_style(title, &styles::sym_small, 0);
  lv_label_set_text(title, LV_SYMBOL_SETTINGS "  Settings");

  g_nopw = lv_button_create(header);
  lv_obj_remove_style_all(g_nopw);
  lv_obj_set_size(g_nopw, LV_SIZE_CONTENT, 22);
  lv_obj_set_style_radius(g_nopw, 6, LV_PART_MAIN);
  lv_obj_set_style_pad_hor(g_nopw, 8, LV_PART_MAIN);
  lv_obj_set_style_bg_color(g_nopw, lv_color_hex(0x2a3548), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(g_nopw, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_ext_click_area(g_nopw, 8);
  lv_obj_add_flag(g_nopw, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(g_nopw, on_remove_click, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* nopw_lbl = lv_label_create(g_nopw);
  lv_obj_add_style(nopw_lbl, &styles::status_text, 0);
  lv_label_set_text(nopw_lbl, "Remove password");
  lv_obj_center(nopw_lbl);

  // Real tappable back button (top-right), matching the detail screen.
  lv_obj_t* back = lv_button_create(header);
  lv_obj_remove_style_all(back);
  lv_obj_set_size(back, 34, 22);
  lv_obj_set_style_radius(back, 6, LV_PART_MAIN);
  lv_obj_set_style_bg_color(back, lv_color_hex(0x2a3548), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(back, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_ext_click_area(back, 10);
  lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, nullptr);
  lv_obj_t* back_lbl = lv_label_create(back);
  lv_label_set_text(back_lbl, LV_SYMBOL_LEFT);
  lv_obj_set_style_text_color(back_lbl, lv_color_hex(0xe7eef7), LV_PART_MAIN);
  lv_obj_center(back_lbl);

  // Network card
  lv_obj_t* net = lv_obj_create(g_scr);
  lv_obj_remove_style_all(net);
  lv_obj_add_style(net, &styles::card, 0);
  lv_obj_set_size(net, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(net, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(net, 2, 0);
  lv_obj_clear_flag(net, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(net, LV_OBJ_FLAG_EVENT_BUBBLE);

  lv_obj_t* net_title = lv_label_create(net);
  lv_obj_add_style(net_title, &styles::muted, 0);
  lv_label_set_text(net_title, "NETWORK");

  g_ssid = add_kv(net, "WiFi");
  g_ip   = add_kv(net, "IP");
  g_rssi = add_kv(net, "Signal");

  // Data card
  lv_obj_t* data = lv_obj_create(g_scr);
  lv_obj_remove_style_all(data);
  lv_obj_add_style(data, &styles::card, 0);
  lv_obj_set_size(data, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(data, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(data, 2, 0);
  lv_obj_clear_flag(data, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(data, LV_OBJ_FLAG_EVENT_BUBBLE);

  lv_obj_t* data_title = lv_label_create(data);
  lv_obj_add_style(data_title, &styles::muted, 0);
  lv_label_set_text(data_title, "STOCK DATA");

  g_refresh = add_kv(data, "Refresh");
  g_syms    = add_kv(data, "Symbols");
  // One line with dots: a wrapping list pushed the rows below off the screen.
  lv_obj_set_height(g_syms, lv_font_get_line_height(lv_obj_get_style_text_font(g_syms, LV_PART_MAIN)));
  g_key     = add_kv(data, "API key");

  // Footer with web admin URL — sits naturally below the cards in flex flow.
  g_url = lv_label_create(g_scr);
  lv_obj_add_style(g_url, &styles::muted, 0);
  lv_label_set_long_mode(g_url, LV_LABEL_LONG_DOT);
  lv_obj_set_width(g_url, LV_PCT(100));
  lv_label_set_text(g_url, "Configure at http://<ip>/");
}

// lv_label_set_text repaints even when the text is the same.
void set_text(lv_obj_t* label, const char* text) {
  if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

void refresh() {
  bool up = WiFi.status() == WL_CONNECTED;
  set_text(g_ssid, up ? WiFi.SSID().c_str() : "not connected");
  lv_obj_set_style_text_color(
      g_ssid, up ? styles::up_color() : styles::dn_color(), 0);

  set_text(g_ip, up ? WiFi.localIP().toString().c_str() : "—");

  char buf[64];
  if (up) {
    snprintf(buf, sizeof(buf), "%ld dBm", (long)WiFi.RSSI());
  } else {
    snprintf(buf, sizeof(buf), "—");
  }
  set_text(g_rssi, buf);

  if (!g_settings) return;
  snprintf(buf, sizeof(buf), "%lus", (unsigned long)g_settings->refreshSeconds());
  set_text(g_refresh, buf);

  auto syms = g_settings->symbols();
  String joined;
  for (size_t i = 0; i < syms.size(); ++i) {
    if (i) joined += ", ";
    joined += syms[i];
  }
  if (joined.length() == 0) joined = "—";
  set_text(g_syms, joined.c_str());

  if (g_settings->webPassword().length()) lv_obj_clear_flag(g_nopw, LV_OBJ_FLAG_HIDDEN);
  else                                    lv_obj_add_flag(g_nopw, LV_OBJ_FLAG_HIDDEN);

  bool has_key = g_settings->apiKey().length() > 0;
  set_text(g_key, has_key ? "set" : "not set");
  lv_obj_set_style_text_color(
      g_key, has_key ? styles::up_color() : styles::dn_color(), 0);

  if (up) {
    snprintf(buf, sizeof(buf), "Configure at http://%s/",
             WiFi.localIP().toString().c_str());
    set_text(g_url, buf);
  } else {
    set_text(g_url, "Configure once connected.");
  }
}

}  // namespace

namespace settings_screen {

void init(SettingsStore* settings) { g_settings = settings; }

void show() {
  build_once();
  refresh();
  g_active = true;
  lv_screen_load(g_scr);
}

void tick() {
  if (!g_active) return;
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  refresh();
}

bool active() { return g_active; }

}  // namespace settings_screen
