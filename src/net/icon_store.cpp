#include "icon_store.h"

#include <esp_partition.h>

#include <algorithm>
#include <atomic>
#include <cstring>

#include "../util/fnv.h"

namespace icon_store {

namespace {

constexpr size_t SECTOR = 4096;

struct Header {
  // Above 65536: at boot the crash-dump code reads this word as a dump's size.
  uint32_t magic;
  uint32_t version;
  uint32_t check;        // over symbol, version and pixels
  char     symbol[20];
};
static_assert(sizeof(Header) == 32 && sizeof(Header) + BYTES <= SECTOR, "one sector per icon");

constexpr uint32_t MAGIC = 0x31434F49;   // "IOC1"; change it with the format

const esp_partition_t* g_part  = nullptr;
const uint8_t*         g_flash = nullptr;   // the partition, mapped
SemaphoreHandle_t      g_uiLock = nullptr;
lv_image_dsc_t         g_image[SLOTS];
std::atomic<bool>      g_ready[SLOTS];
std::atomic<uint32_t>  g_revision{1};
int                    g_failures = 0;      // icons that did not read back
constexpr int          MAX_FAILURES = 10;   // then leave the flash alone

const Header& header(int slot) {
  return *reinterpret_cast<const Header*>(g_flash + slot * SECTOR);
}

uint32_t check_start(const char* symbol, uint32_t version) {
  return util::fnv1a(&version, sizeof(version), util::fnv1a(symbol, strlen(symbol)));
}

bool intact(int slot) {
  const Header& h = header(slot);
  if (h.magic != MAGIC || h.symbol[sizeof(h.symbol) - 1] != 0) return false;
  return util::fnv1a(&h + 1, BYTES, check_start(h.symbol, h.version)) == h.check;
}

int slot_of(const String& symbol) {
  for (int i = 0; i < SLOTS; ++i) {
    if (g_ready[i] && symbol == header(i).symbol) return i;
  }
  return -1;
}

// The stock's own slot, else an empty one, else that of a stock no longer listed.
int slot_for(const String& symbol, const std::vector<String>& watchlist) {
  if (!g_flash || g_failures >= MAX_FAILURES || symbol.length() >= sizeof(Header::symbol)) return -1;
  int slot = slot_of(symbol);
  for (int i = 0; slot < 0 && i < SLOTS; ++i) {
    if (!g_ready[i]) slot = i;
  }
  for (int i = 0; slot < 0 && i < SLOTS; ++i) {
    const bool listed = std::any_of(watchlist.begin(), watchlist.end(),
                                    [&](const String& s) { return s == header(i).symbol; });
    if (!listed) slot = i;
  }
  return slot;
}

}  // namespace

void begin(SemaphoreHandle_t uiLock) {
  g_uiLock = uiLock;
  g_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                    ESP_PARTITION_SUBTYPE_DATA_COREDUMP, nullptr);
  const void* mapped = nullptr;
  spi_flash_mmap_handle_t handle;
  if (!g_part || g_part->size < SLOTS * SECTOR ||
      esp_partition_mmap(g_part, 0, SLOTS * SECTOR, SPI_FLASH_MMAP_DATA, &mapped, &handle) != ESP_OK) {
    log_e("[icon] no flash for icons, showing letters");
    return;
  }
  g_flash = static_cast<const uint8_t*>(mapped);

  int found = 0;
  for (int i = 0; i < SLOTS; ++i) {
    lv_image_dsc_t& image = g_image[i];
    image.header.magic  = LV_IMAGE_HEADER_MAGIC;
    image.header.cf     = LV_COLOR_FORMAT_RGB565A8;
    image.header.w      = SIDE;
    image.header.h      = SIDE;
    image.header.stride = SIDE * 2;
    image.data          = g_flash + i * SECTOR + sizeof(Header);
    image.data_size     = BYTES;
    g_ready[i] = intact(i);
    found += g_ready[i];
  }
  log_i("[icon] %d stored", found);
}

const lv_image_dsc_t* find(const String& symbol) {
  const int slot = slot_of(symbol);
  return slot < 0 ? nullptr : &g_image[slot];
}

uint32_t revision() { return g_revision; }

bool current(const String& symbol, uint32_t version) {
  const int slot = slot_of(symbol);
  return slot >= 0 && header(slot).version == version;
}

Writer::Writer(const String& symbol, uint32_t version, const std::vector<String>& watchlist)
    : _symbol(symbol), _version(version), _slot(slot_for(symbol, watchlist)),
      _check(check_start(symbol.c_str(), version)) {
  if (_slot < 0) return;
  // Not while the UI is drawing from this slot.
  xSemaphoreTake(g_uiLock, portMAX_DELAY);
  g_ready[_slot] = false;
  ++g_revision;
  xSemaphoreGive(g_uiLock);
  _ok = esp_partition_erase_range(g_part, _slot * SECTOR, SECTOR) == ESP_OK;
}

bool Writer::write(const uint8_t* data, size_t n) {
  _ok = _ok && _at + n <= BYTES &&
        esp_partition_write(g_part, _slot * SECTOR + sizeof(Header) + _at, data, n) == ESP_OK;
  _check = util::fnv1a(data, n, _check);
  _at += n;
  return _ok;
}

bool Writer::finish() {
  if (_at != BYTES) return false;   // download cut off
  Header h = {};
  h.magic   = MAGIC;
  h.version = _version;
  h.check   = _check;
  strncpy(h.symbol, _symbol.c_str(), sizeof(h.symbol) - 1);
  // Last, so a power cut on the way leaves no half icon. intact() reads it back.
  if (!_ok || esp_partition_write(g_part, _slot * SECTOR, &h, sizeof(h)) != ESP_OK || !intact(_slot)) {
    ++g_failures;
    log_e("[icon] %s did not read back", h.symbol);
    return false;
  }
  g_ready[_slot] = true;
  ++g_revision;
  return true;
}

}  // namespace icon_store
