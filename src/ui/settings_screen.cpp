#include "settings_screen.h"

#include <Arduino.h>
#include <WiFi.h>

#include "../config.h"
#include "../settings/settings_store.h"
#include "confirm.h"
#include "draw.h"
#include "list_screen.h"

namespace {

SettingsStore* g_settings = nullptr;
lv_obj_t*      g_screen   = nullptr;   // exists only while it is shown
lv_obj_t*      g_qr       = nullptr;
int            g_pressed  = -1;

constexpr int QR = 132;   // with its white border
constexpr draw::Button BUTTONS[] = {{274, 6, 38, 34}, {156, 201, 156, 30}};
constexpr int BACK = 0, REMOVE_PASSWORD = 1;

struct Values {
  String wifi, signal, address, refresh;
  bool   online = false, token = false, password = false;

  bool operator!=(const Values& o) const {
    return wifi != o.wifi || signal != o.signal || address != o.address || refresh != o.refresh ||
           online != o.online || token != o.token || password != o.password;
  }
};
Values g_values;

Values load() {
  Values v;
  v.online = WiFi.status() == WL_CONNECTED;
  if (v.online) {
    const long dbm = WiFi.RSSI();
    v.wifi    = WiFi.SSID();
    v.signal  = String(dbm) + (dbm > -67 ? " dBm, good" : dbm > -78 ? " dBm, fair" : " dBm, weak");
    v.address = "http://" + WiFi.localIP().toString() + "/";
  }
  v.refresh  = "every " + String(g_settings->refreshSeconds()) + " s";
  v.token    = g_settings->apiKey().length() > 0;
  v.password = g_settings->webPassword().length() > 0;
  return v;
}

void refresh() {
  const Values next = load();
  if (!(next != g_values)) return;
  if (next.address != g_values.address && next.online) {
    lv_qrcode_update(g_qr, next.address.c_str(), next.address.length());
  }
  lv_obj_set_hidden(g_qr, !next.online);
  g_values = next;
  lv_obj_invalidate(g_screen);
}

void paint_value(const draw::Canvas& c, int y, const char* name, const char* value,
                 uint32_t color = draw::TEXT) {
  draw::text(c, 12, y, 54, name, lv_font_montserrat_12, draw::MUTED);
  draw::text(c, 66, y, 86, value, lv_font_montserrat_12, color);
}

void paint(const draw::Canvas& c) {
  const Values& v = g_values;
  draw::text(c, 12, 12, 200, "Settings", lv_font_montserrat_18, draw::TEXT);
  draw::button(c, BUTTONS[BACK], LV_SYMBOL_LEFT, lv_font_montserrat_16, draw::BUTTON, draw::TEXT,
               g_pressed == BACK);

  if (v.online) {
    constexpr int X = 12 + QR + 12, W = cfg::SCREEN_W - 8 - X;
    draw::text(c, X, 52, W, "To change them, scan", lv_font_montserrat_12, draw::MUTED);
    draw::text(c, X, 67, W, "the code or open:", lv_font_montserrat_12, draw::MUTED);
    draw::text(c, X, 85, W, v.address.c_str(),
               draw::fitting_font(v.address.c_str(), W, lv_font_montserrat_16), draw::TEXT);
    draw::text(c, X, 122, W, "WiFi", lv_font_montserrat_12, draw::MUTED);
    draw::text(c, X, 137, W, v.wifi.c_str(),
               draw::fitting_font(v.wifi.c_str(), W, lv_font_montserrat_16), draw::UP);
    draw::text(c, X, 158, W, v.signal.c_str(), lv_font_montserrat_12, draw::MUTED);
  } else {
    draw::text(c, 0, 92, cfg::SCREEN_W, "Not connected to WiFi", lv_font_montserrat_18, draw::DOWN,
               LV_TEXT_ALIGN_CENTER);
    draw::text(c, 0, 118, cfg::SCREEN_W, "The settings page needs the network.",
               lv_font_montserrat_14, draw::MUTED, LV_TEXT_ALIGN_CENTER);
  }

  paint_value(c, 187, "Prices", v.refresh.c_str());
  paint_value(c, 203, "Server", v.token ? "token saved" : "no token", v.token ? draw::TEXT : draw::DOWN);
  paint_value(c, 219, "Version", cfg::FW_VERSION);
  if (v.password) {
    draw::button(c, BUTTONS[REMOVE_PASSWORD], "Remove password", lv_font_montserrat_14, draw::BUTTON,
                 draw::TEXT, g_pressed == REMOVE_PASSWORD);
  }
}

int touched_button(lv_event_t* e) {
  return draw::button_at(e, BUTTONS, g_values.password ? 2 : 1);
}

// The way back in after a forgotten web password: it needs the device in hand.
void remove_password() { g_settings->setWebPassword(""); }

void on_event(lv_event_t* e) {
  switch (lv_event_get_code(e)) {
    case LV_EVENT_DRAW_MAIN:
      paint(draw::Canvas(e));
      break;
    case LV_EVENT_PRESSED:
      g_pressed = touched_button(e);
      lv_obj_invalidate(g_screen);
      break;
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
      g_pressed = -1;
      lv_obj_invalidate(g_screen);
      break;
    case LV_EVENT_CLICKED: {
      const int button = touched_button(e);
      if (button == BACK) list_screen::show();
      if (button == REMOVE_PASSWORD) {
        confirm::ask("Remove password", "Anyone in this network can then open the web settings page.",
                     "Remove", remove_password);
      }
      break;
    }
    case LV_EVENT_SCREEN_UNLOADED:
      lv_obj_delete_async(g_screen);
      g_screen = nullptr;
      g_values = Values();
      break;
    default:
      break;
  }
}

}  // namespace

namespace settings_screen {

void show(SettingsStore* settings) {
  if (g_screen) return;
  g_settings = settings;
  g_pressed  = -1;
  g_screen   = draw::create(nullptr, draw::DARK, on_event);
  g_qr       = lv_qrcode_create(g_screen);
  lv_qrcode_set_size(g_qr, QR);
  lv_qrcode_set_quiet_zone(g_qr, true);
  lv_obj_set_pos(g_qr, 12, 46);
  refresh();
  lv_screen_load(g_screen);
}

void tick() {
  if (!g_screen) return;
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  refresh();
}

}  // namespace settings_screen
