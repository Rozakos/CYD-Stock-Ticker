#pragma once
#include <cstddef>
#include <random>
inline void esp_fill_random(void* p, size_t n) {
  static std::random_device rd;
  for (size_t i = 0; i < n; ++i) static_cast<unsigned char*>(p)[i] = (unsigned char)rd();
}
