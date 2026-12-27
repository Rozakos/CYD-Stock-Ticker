#pragma once
// The crash-dump partition (64 KB of flash) as plain memory. Erasing sets all
// bits and writing can only clear them, as on the chip.

#include <cstdint>
#include <cstring>

typedef int esp_err_t;
#define ESP_OK   0
#define ESP_FAIL -1

#define ESP_PARTITION_TYPE_DATA             1
#define ESP_PARTITION_SUBTYPE_DATA_COREDUMP 3
#define SPI_FLASH_MMAP_DATA                 0
typedef uint32_t spi_flash_mmap_handle_t;

struct esp_partition_t {
  uint32_t size;
};

namespace sim_flash {
inline constexpr uint32_t SIZE = 0x10000;
inline uint8_t* bytes() {
  static uint8_t* area = static_cast<uint8_t*>(std::memset(new uint8_t[SIZE], 0xFF, SIZE));
  return area;
}
}  // namespace sim_flash

inline const esp_partition_t* esp_partition_find_first(int, int, const char*) {
  static const esp_partition_t part = {sim_flash::SIZE};
  return &part;
}

inline esp_err_t esp_partition_mmap(const esp_partition_t*, size_t offset, size_t, int,
                                    const void** out, spi_flash_mmap_handle_t* handle) {
  *out    = sim_flash::bytes() + offset;
  *handle = 1;
  return ESP_OK;
}

inline esp_err_t esp_partition_erase_range(const esp_partition_t*, size_t offset, size_t size) {
  if (offset % 4096 || size % 4096 || offset + size > sim_flash::SIZE) return ESP_FAIL;
  std::memset(sim_flash::bytes() + offset, 0xFF, size);
  return ESP_OK;
}

inline esp_err_t esp_partition_write(const esp_partition_t*, size_t offset, const void* src, size_t size) {
  if (offset + size > sim_flash::SIZE) return ESP_FAIL;
  for (size_t i = 0; i < size; ++i) sim_flash::bytes()[offset + i] &= static_cast<const uint8_t*>(src)[i];
  return ESP_OK;
}
