#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <lvgl.h>

#include <vector>

// Company icons. The server prepares them (36x36, RGB565 plus one alpha byte per
// pixel), so nothing is decoded here, and they are drawn straight from flash:
// they take no RAM however many there are.
//
// They live in the partition for crash dumps, which nobody reads, one 4 KB
// sector each. A crash writes over them; they are simply downloaded again.
namespace icon_store {

inline constexpr int    SIDE  = 36;
inline constexpr size_t BYTES = SIDE * SIDE * 3;
inline constexpr int    SLOTS = 16;

// `uiLock` is the lock the UI task holds while it draws.
void begin(SemaphoreHandle_t uiLock);

// UI task: the icon of `symbol`, or nullptr while there is none.
const lv_image_dsc_t* find(const String& symbol);
// Changes whenever find() may answer differently.
uint32_t revision();

// Net task: is this version of the icon stored already?
bool current(const String& symbol, uint32_t version);

// Net task: replaces one icon with exactly BYTES bytes from the server. Until
// finish() succeeds the stock has no icon.
class Writer {
 public:
  // Icons of stocks that are not in `watchlist` may be overwritten.
  Writer(const String& symbol, uint32_t version, const std::vector<String>& watchlist);
  bool write(const uint8_t* data, size_t n);
  bool finish();

 private:
  const String& _symbol;
  uint32_t      _version;
  int           _slot;       // -1: no room
  size_t        _at = 0;
  uint32_t      _check;
  bool          _ok = false;
};

}  // namespace icon_store
