#include "wifi_setup_screen.h"

#include "../config.h"
#include "../net/wifi_mgr.h"
#include "draw.h"

namespace {

lv_obj_t* g_screen = nullptr;   // exists only while it is shown
String    g_ssid;
String    g_status;
uint32_t  g_color = draw::MUTED;

constexpr int QR     = 184;   // with its white border
constexpr int TEXT_X = 8 + QR + 10, TEXT_W = cfg::SCREEN_W - 4 - TEXT_X;

void paint(const draw::Canvas& c) {
  draw::text(c, TEXT_X, 22, TEXT_W, "WiFi setup", lv_font_montserrat_18, draw::TEXT);
  draw::paragraph(c, TEXT_X, 52, TEXT_W, "Scan the code\nor join:", lv_font_montserrat_12, draw::MUTED);
  draw::text(c, TEXT_X, 84, TEXT_W, g_ssid.c_str(),
             draw::fitting_font(g_ssid.c_str(), TEXT_W, lv_font_montserrat_16), draw::TEXT);
  draw::paragraph(c, TEXT_X, 110, TEXT_W, "then open", lv_font_montserrat_12, draw::MUTED);
  draw::text(c, TEXT_X, 126, TEXT_W, "192.168.4.1", lv_font_montserrat_16, draw::TEXT);
  draw::paragraph(c, TEXT_X, 156, TEXT_W, g_status.c_str(), lv_font_montserrat_12, g_color);
}

void on_event(lv_event_t* e) {
  switch (lv_event_get_code(e)) {
    case LV_EVENT_DRAW_MAIN:
      paint(draw::Canvas(e));
      break;
    case LV_EVENT_SCREEN_UNLOADED:
      lv_obj_delete_async(g_screen);
      g_screen = nullptr;
      break;
    default:
      break;
  }
}

void set_status(const String& text, uint32_t color) {
  if (text == g_status && color == g_color) return;
  g_status = text;
  g_color  = color;
  draw::repaint(g_screen, TEXT_X, 156, TEXT_W, cfg::SCREEN_H - 156);
}

}  // namespace

namespace wifi_setup_screen {

void show(const String& ap_ssid, const String& ap_pass) {
  if (g_screen) return;
  g_ssid   = ap_ssid;
  g_screen = draw::create(nullptr, draw::DARK, on_event);
  lv_obj_t* qr = lv_qrcode_create(g_screen);
  lv_qrcode_set_size(qr, QR);
  lv_qrcode_set_quiet_zone(qr, true);
  lv_obj_set_pos(qr, 8, (cfg::SCREEN_H - QR) / 2);
  const String network = String("WIFI:T:") + (ap_pass.length() ? "WPA" : "nopass") + ";S:" + ap_ssid +
                         ";P:" + ap_pass + ";;";
  lv_qrcode_update(qr, network.c_str(), network.length());
  tick();
  lv_screen_load(g_screen);
}

void tick() {
  if (!g_screen) return;
  switch (wifi_mgr::staStatus()) {
    case wifi_mgr::StaStatus::Connecting: {
      // Joining takes up to 15 s; the moving dots show that something happens.
      static uint8_t dots = 0;
      dots = (dots + 1) % 4;
      set_status(String("Connecting") + &"..."[3 - dots], draw::MUTED);
      break;
    }
    case wifi_mgr::StaStatus::Connected:
      set_status(LV_SYMBOL_OK " Connected\n" + wifi_mgr::ip(), draw::UP);
      break;
    case wifi_mgr::StaStatus::Failed:
      set_status(String(LV_SYMBOL_WARNING " ") + wifi_mgr::lastFailMessage() +
                     ".\nJoin the network\nabove and try again.",
                 draw::DOWN);
      break;
    default:
      set_status("Waiting for setup...", draw::MUTED);
      break;
  }
}

}  // namespace wifi_setup_screen
