#pragma once

#include <stddef.h>
#include <stdint.h>

namespace util {

// FNV-1a. Pass the previous result as `h` to continue over more data.
inline uint32_t fnv1a(const void* data, size_t n, uint32_t h = 2166136261u) {
  for (const uint8_t* p = static_cast<const uint8_t*>(data); n--; ++p) h = (h ^ *p) * 16777619u;
  return h;
}

}  // namespace util
