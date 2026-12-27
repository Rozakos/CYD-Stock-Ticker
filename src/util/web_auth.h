#pragma once

// Web password: salted hash record, sessions and a wrong-try lock. No Arduino
// dependencies: unit-tested on the host. Random bytes come from the caller.

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "sha256.h"

namespace webauth {

constexpr size_t kMinPassword = 4;
constexpr size_t kMaxPassword = 64;
constexpr size_t kSaltBytes   = 16;
constexpr size_t kTokenBytes  = 16;
constexpr size_t kTokenChars  = kTokenBytes * 2;
// "v1$" + 32 hex salt + "$" + 64 hex hash + NUL
constexpr size_t kRecordSize  = 3 + 32 + 1 + 64 + 1;
// About 0.1 s on the ESP32; the request task's watchdog allows 5 s.
constexpr int    kRounds      = 2000;

inline void to_hex(const uint8_t* in, size_t n, char* out) {
  static const char d[] = "0123456789abcdef";
  for (size_t i = 0; i < n; ++i) {
    out[2 * i]     = d[in[i] >> 4];
    out[2 * i + 1] = d[in[i] & 15];
  }
  out[2 * n] = 0;
}

inline bool password_length_ok(const char* pw) {
  const size_t n = strlen(pw);
  return n >= kMinPassword && n <= kMaxPassword;
}

// Writes the record that is stored instead of the password.
inline void make_record(const char* pw, const uint8_t salt[kSaltBytes], char out[kRecordSize]) {
  uint8_t h[32];
  {
    util::Sha256 s;
    s.update(salt, kSaltBytes);
    s.update(pw, strlen(pw));
    s.finish(h);
  }
  for (int i = 1; i < kRounds; ++i) {
    util::Sha256 s;
    s.update(h, sizeof(h));
    s.update(salt, kSaltBytes);
    s.update(pw, strlen(pw));
    s.finish(h);
  }
  memcpy(out, "v1$", 3);
  to_hex(salt, kSaltBytes, out + 3);
  out[35] = '$';
  to_hex(h, sizeof(h), out + 36);
}

// Constant time for equal lengths.
inline bool same_text(const char* a, const char* b) {
  const size_t n = strlen(a);
  if (strlen(b) != n) return false;
  uint8_t diff = 0;
  for (size_t i = 0; i < n; ++i) diff |= (uint8_t)(a[i] ^ b[i]);
  return diff == 0;
}

inline bool verify(const char* record, const char* pw) {
  if (strlen(record) != kRecordSize - 1 || memcmp(record, "v1$", 3) != 0) return false;
  if (strlen(pw) > kMaxPassword) return false;
  uint8_t salt[kSaltBytes];
  for (size_t i = 0; i < kSaltBytes; ++i) {
    uint8_t byte = 0;
    for (int k = 0; k < 2; ++k) {
      const char c = record[3 + 2 * i + k];
      byte = (uint8_t)(byte << 4 | (c >= 'a' ? c - 'a' + 10 : c - '0'));
    }
    salt[i] = byte;
  }
  char again[kRecordSize];
  make_record(pw, salt, again);
  return same_text(record, again);
}

// Logged-in browsers. Lives in RAM: a restart logs everyone out.
class Sessions {
 public:
  void add(const uint8_t random[kTokenBytes], char out[kTokenChars + 1]) {
    to_hex(random, kTokenBytes, slot_[next_]);
    memcpy(out, slot_[next_], kTokenChars + 1);
    next_ = (next_ + 1) % kSlots;
  }
  bool contains(const char* token) const {
    if (strlen(token) != kTokenChars) return false;
    bool found = false;
    for (const auto& s : slot_) found = same_text(s, token) || found;
    return found;
  }
  void remove(const char* token) {
    for (auto& s : slot_)
      if (strlen(token) == kTokenChars && same_text(s, token)) s[0] = 0;
  }
  void clear() {
    for (auto& s : slot_) s[0] = 0;
  }

 private:
  static constexpr int kSlots = 4;
  char slot_[kSlots][kTokenChars + 1] = {};
  int  next_ = 0;
};

// After 5 wrong tries, refuses all tries for 30 s.
class Lockout {
 public:
  bool locked(uint32_t now) {
    if (fails_ < kTries) return false;
    if (now - since_ < kWaitMs) return true;
    fails_ = 0;
    return false;
  }
  void failed(uint32_t now) { if (++fails_ >= kTries) since_ = now; }
  void succeeded() { fails_ = 0; }

  static constexpr int      kTries  = 5;
  static constexpr uint32_t kWaitMs = 30000;

 private:
  int      fails_ = 0;
  uint32_t since_ = 0;
};

}  // namespace webauth
