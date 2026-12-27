#pragma once
#include <cstdint>
#define ESP_MAC_WIFI_STA 0
inline void esp_read_mac(uint8_t* m, int) {
  const uint8_t fake[6] = {0x24, 0x6F, 0x28, 0x00, 0xAB, 0x12};
  for (int i = 0; i < 6; ++i) m[i] = fake[i];
}
