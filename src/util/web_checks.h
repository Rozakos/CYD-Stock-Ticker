#pragma once

// Input checks of the web admin. No Arduino dependencies: unit-tested on the host.

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <algorithm>

namespace webcheck {

// Keeps a request (and the batch quote fetch it implies) small on this heap.
constexpr size_t kMaxSymbols = 16;

inline bool is_alnum(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

// Same character set the quote API accepts: A-Z 0-9 . - ^ (BRK.B, BTC-USD, ^GSPC).
inline bool valid_symbol(const char* s) {
  const size_t n = strlen(s);
  if (n == 0 || n > 12) return false;
  for (size_t i = 0; i < n; ++i) {
    if (!(is_alnum(s[i]) || s[i] == '.' || s[i] == '-' || s[i] == '^')) return false;
  }
  return true;
}

// Whole number of seconds, 15..3600. "20abc" and "" are refused.
inline bool parse_refresh(const char* s, long lo, long hi, long& out) {
  char* end = nullptr;
  const long v = strtol(s, &end, 10);
  if (end == s) return false;
  while (*end == ' ') ++end;
  if (*end || v < lo || v > hi) return false;
  out = v;
  return true;
}

// Non-negative decimal number; a comma works as the decimal point too.
inline bool parse_decimal(const char* s, float& out) {
  char buf[24];
  const size_t n = strlen(s);
  if (n == 0 || n >= sizeof(buf)) return false;
  for (size_t i = 0; i <= n; ++i) buf[i] = s[i] == ',' ? '.' : s[i];
  char* end = nullptr;
  const float v = strtof(buf, &end);
  if (end == buf || *end || !isfinite(v) || v < 0.0f || v > 1e9f) return false;
  out = v;
  return true;
}

// The watchlist may hold kMaxSymbols. A board that already has more keeps them
// and may reorder or remove, but not add.
template <typename List>
bool list_allowed(const List& current, const List& next) {
  if (next.size() <= kMaxSymbols) return true;
  if (next.size() > current.size()) return false;
  for (const auto& s : next) {
    if (std::find(current.begin(), current.end(), s) == current.end()) return false;
  }
  return true;
}

// Moves `item` one place up (dir < 0) or down. False if nothing changed.
template <typename List, typename Item>
bool move_item(List& list, const Item& item, int dir) {
  for (size_t i = 0; i < list.size(); ++i) {
    if (!(list[i] == item)) continue;
    if (dir < 0 && i > 0) { std::swap(list[i], list[i - 1]); return true; }
    if (dir > 0 && i + 1 < list.size()) { std::swap(list[i], list[i + 1]); return true; }
    return false;
  }
  return false;
}

// A name that only resolves on a home network: an IPv4 address, a name without
// dots, or a local suffix. Refusing other names blocks DNS rebinding.
inline bool host_is_local(const char* host) {
  char name[80];
  size_t n = strcspn(host, ":");
  if (n == 0 || n >= sizeof(name)) return false;
  memcpy(name, host, n);
  if (name[n - 1] == '.') --n;
  name[n] = 0;
  if (!strchr(name, '.')) return true;
  if (strspn(name, "0123456789.") == n) return true;
  static const char* const kSuffix[] = {".local", ".lan", ".home", ".home.arpa",
                                        ".internal", ".fritz.box"};
  for (const char* suffix : kSuffix) {
    const size_t m = strlen(suffix);
    if (n > m && strcasecmp(name + n - m, suffix) == 0) return true;
  }
  return false;
}

// May this request change something? Browsers send Origin with every POST, so
// a form on another site never matches. Apps and scripts send none.
inline bool change_allowed(const char* origin, const char* host, const char* fetch_site) {
  if (!host_is_local(host)) return false;
  if (strcmp(fetch_site, "cross-site") == 0 || strcmp(fetch_site, "same-site") == 0)
    return false;
  if (!*origin) return true;
  return strncasecmp(origin, "http://", 7) == 0 && strcasecmp(origin + 7, host) == 0;
}

// Copies the value of cookie `name` out of a Cookie header.
inline bool cookie_value(const char* header, const char* name, char* out, size_t cap) {
  const size_t n = strlen(name);
  const char* p = header;
  while (*p) {
    while (*p == ' ' || *p == ';') ++p;
    const size_t len = strcspn(p, ";");
    if (len > n && p[n] == '=' && strncmp(p, name, n) == 0) {
      const size_t v = len - n - 1;
      if (v >= cap) return false;
      memcpy(out, p + n + 1, v);
      out[v] = 0;
      return true;
    }
    p += len;
  }
  return false;
}

}  // namespace webcheck
