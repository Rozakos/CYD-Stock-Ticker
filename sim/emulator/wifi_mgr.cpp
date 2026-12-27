// Replaces src/net/wifi_mgr.cpp in the emulator, which has no WiFi chip: the
// board is on the network card that QEMU offers instead.
#include "../../src/net/wifi_mgr.h"

#include <WiFi.h>
#include <esp_eth.h>
#include <esp_eth_netif_glue.h>
#include <esp_netif.h>

extern void tcpipInit();
extern "C" esp_eth_mac_t* esp_eth_mac_new_openeth(const eth_mac_config_t*);

namespace wifi_mgr {
namespace {

String g_ip;

// The memory the real WiFi driver keeps for itself, in blocks of about its
// sizes. With 40 KB, firmware 1.1.0 has as much left here as it had on a board
// (19 KB free with 4 stocks).
void take_wifi_memory() {
  const size_t blocks[] = {6656, 1664, 1664, 1664, 1664, 3072, 2048, 4096, 1024, 512, 2560, 1664, 1664};
  size_t left = 40 * 1024;
  for (int i = 0; left; i = (i + 1) % 13) {
    const size_t n = blocks[i] < left ? blocks[i] : left;
    if (!malloc(n)) return;
    left -= n;
  }
}

}  // namespace

void begin(SettingsStore&) {
  tcpipInit();
  take_wifi_memory();
  tcpip_adapter_set_default_eth_handlers();
  esp_netif_config_t netif_config = ESP_NETIF_DEFAULT_ETH();
  esp_netif_t* netif = esp_netif_new(&netif_config);
  eth_mac_config_t mac = ETH_MAC_DEFAULT_CONFIG();
  eth_phy_config_t phy = ETH_PHY_DEFAULT_CONFIG();
  phy.phy_addr       = 1;
  phy.reset_gpio_num = -1;
  esp_eth_config_t config = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac), esp_eth_phy_new_dp83848(&phy));
  esp_eth_handle_t card = nullptr;
  ESP_ERROR_CHECK(esp_eth_driver_install(&config, &card));
  esp_netif_attach(netif, esp_eth_new_netif_glue(card));
  esp_eth_start(card);
  for (int i = 0; i < 200 && !g_ip.length(); ++i) {
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_netif_ip_info_t info = {};
    esp_netif_get_ip_info(netif, &info);
    if (info.ip.addr) g_ip = IPAddress(info.ip.addr).toString();
  }
  WiFi._setStatus(connected() ? WL_CONNECTED : WL_DISCONNECTED);
  log_i("[emu] network %s", connected() ? g_ip.c_str() : "DOWN");
}

void        retrySta(SettingsStore&) {}
bool        connect(const String&, const String&) { return connected(); }
void        startApFallback() {}
bool        connected() { return g_ip.length() > 0; }
bool        apActive() { return false; }
StaStatus   staStatus() { return connected() ? StaStatus::Connected : StaStatus::Failed; }
const char* lastFailMessage() { return ""; }
String      ip() { return g_ip; }
String      apSsid() { return ""; }
String      apPass() { return ""; }

}  // namespace wifi_mgr
