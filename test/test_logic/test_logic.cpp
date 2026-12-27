// Host tests of the hardware-free logic: input checks, the 16-stock limit,
// reordering, request origin, password, battery curve and dimming.
#include <unity.h>

#include <string>
#include <vector>

#include "../../src/util/battery_math.h"
#include "../../src/util/dimmer.h"
#include "../../src/util/web_auth.h"
#include "../../src/util/web_checks.h"

using List = std::vector<std::string>;

void setUp() {}
void tearDown() {}

static List numbered(size_t n) {
  List l;
  for (size_t i = 0; i < n; ++i) l.push_back("S" + std::to_string(i));
  return l;
}

void test_symbols() {
  for (const char* ok : {"A", "AMD", "BRK.B", "BTC-USD", "^GSPC", "amd"})
    TEST_ASSERT_TRUE_MESSAGE(webcheck::valid_symbol(ok), ok);
  for (const char* bad : {"", "ABCDEFGHIJKLM", "A B", "A<B", "A&B", "A,B", "A'", "A/B", "A=1"})
    TEST_ASSERT_FALSE_MESSAGE(webcheck::valid_symbol(bad), bad);
}

void test_refresh() {
  long v = 0;
  TEST_ASSERT_TRUE(webcheck::parse_refresh("15", 15, 3600, v));
  TEST_ASSERT_EQUAL(15, v);
  TEST_ASSERT_TRUE(webcheck::parse_refresh("3600", 15, 3600, v));
  for (const char* bad : {"14", "3601", "", "abc", "20abc", "1.5", "-20", "99999999999999999999"})
    TEST_ASSERT_FALSE_MESSAGE(webcheck::parse_refresh(bad, 15, 3600, v), bad);
}

void test_decimal() {
  float v = 0;
  TEST_ASSERT_TRUE(webcheck::parse_decimal("2.5", v));
  TEST_ASSERT_EQUAL_FLOAT(2.5f, v);
  TEST_ASSERT_TRUE(webcheck::parse_decimal("3,95", v));
  TEST_ASSERT_EQUAL_FLOAT(3.95f, v);
  for (const char* bad : {"", "x", "1.2.3", "-1", "nan", "inf", "1e99", "5 shares"})
    TEST_ASSERT_FALSE_MESSAGE(webcheck::parse_decimal(bad, v), bad);
}

void test_limit() {
  TEST_ASSERT_TRUE(webcheck::list_allowed(numbered(15), numbered(16)));
  TEST_ASSERT_FALSE(webcheck::list_allowed(numbered(16), numbered(17)));
  // A board that already has 20 keeps them: reorder and remove, never add.
  List twenty = numbered(20), reordered = twenty, fewer = numbered(18), swapped = twenty;
  std::swap(reordered[0], reordered[19]);
  swapped[3] = "NEW";
  TEST_ASSERT_TRUE(webcheck::list_allowed(twenty, reordered));
  TEST_ASSERT_TRUE(webcheck::list_allowed(twenty, fewer));
  TEST_ASSERT_FALSE(webcheck::list_allowed(twenty, swapped));
  TEST_ASSERT_FALSE(webcheck::list_allowed(twenty, numbered(21)));
}

void test_move() {
  List l = {"A", "B", "C"};
  TEST_ASSERT_TRUE(webcheck::move_item(l, std::string("B"), -1));
  TEST_ASSERT_TRUE((l == List{"B", "A", "C"}));
  TEST_ASSERT_TRUE(webcheck::move_item(l, std::string("B"), 1));
  TEST_ASSERT_TRUE((l == List{"A", "B", "C"}));
  TEST_ASSERT_FALSE(webcheck::move_item(l, std::string("A"), -1));
  TEST_ASSERT_FALSE(webcheck::move_item(l, std::string("C"), 1));
  TEST_ASSERT_FALSE(webcheck::move_item(l, std::string("Z"), 1));
  TEST_ASSERT_TRUE((l == List{"A", "B", "C"}));
}

void test_origin() {
  using webcheck::change_allowed;
  TEST_ASSERT_TRUE(change_allowed("", "192.168.1.9", ""));                        // the app
  TEST_ASSERT_TRUE(change_allowed("http://192.168.1.9", "192.168.1.9", ""));
  TEST_ASSERT_TRUE(change_allowed("http://cyd-ticker-ab12.local", "cyd-ticker-ab12.local", ""));
  TEST_ASSERT_TRUE(change_allowed("", "esp32", ""));
  TEST_ASSERT_FALSE(change_allowed("http://evil.example", "192.168.1.9", ""));
  TEST_ASSERT_FALSE(change_allowed("null", "192.168.1.9", ""));
  TEST_ASSERT_FALSE(change_allowed("http://192.168.1.90", "192.168.1.9", ""));
  TEST_ASSERT_FALSE(change_allowed("", "192.168.1.9", "cross-site"));
  // DNS rebinding: a public name pointed at the board.
  TEST_ASSERT_FALSE(change_allowed("http://evil.example", "evil.example", ""));
  TEST_ASSERT_FALSE(change_allowed("", "192.168.1.9.evil.example", ""));
  TEST_ASSERT_FALSE(change_allowed("", "", ""));
}

void test_cookie() {
  char out[40];
  TEST_ASSERT_TRUE(webcheck::cookie_value("a=1; cyd_s=abc; z=2", "cyd_s", out, sizeof(out)));
  TEST_ASSERT_EQUAL_STRING("abc", out);
  TEST_ASSERT_FALSE(webcheck::cookie_value("xcyd_s=abc", "cyd_s", out, sizeof(out)));
  TEST_ASSERT_FALSE(webcheck::cookie_value("", "cyd_s", out, sizeof(out)));
  TEST_ASSERT_FALSE(webcheck::cookie_value("cyd_s=0123456789", "cyd_s", out, 5));
}

void test_sha256() {
  uint8_t h[32];
  char hex[65];
  util::Sha256 a;
  a.update("abc", 3);
  a.finish(h);
  webauth::to_hex(h, 32, hex);
  TEST_ASSERT_EQUAL_STRING("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", hex);
  const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  util::Sha256 b;
  b.update(two, 56);
  b.finish(h);
  webauth::to_hex(h, 32, hex);
  TEST_ASSERT_EQUAL_STRING("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", hex);
}

void test_password() {
  uint8_t salt[16] = {1, 2, 3}, other[16] = {9};
  char rec[webauth::kRecordSize], rec2[webauth::kRecordSize];
  webauth::make_record("hunter22", salt, rec);
  webauth::make_record("hunter22", other, rec2);
  TEST_ASSERT_NULL(strstr(rec, "hunter22"));
  TEST_ASSERT_TRUE(strcmp(rec, rec2) != 0);       // salted
  TEST_ASSERT_TRUE(webauth::verify(rec, "hunter22"));
  TEST_ASSERT_TRUE(webauth::verify(rec2, "hunter22"));
  TEST_ASSERT_FALSE(webauth::verify(rec, "hunter23"));
  TEST_ASSERT_FALSE(webauth::verify(rec, ""));
  TEST_ASSERT_FALSE(webauth::verify("", "hunter22"));
  TEST_ASSERT_FALSE(webauth::verify("v1$zz", "hunter22"));
  TEST_ASSERT_FALSE(webauth::password_length_ok("abc"));
  TEST_ASSERT_TRUE(webauth::password_length_ok("abcd"));
  TEST_ASSERT_FALSE(webauth::password_length_ok(std::string(65, 'x').c_str()));
}

void test_sessions_and_lockout() {
  webauth::Sessions s;
  char first[33], t[33];
  uint8_t r[16] = {1};
  s.add(r, first);
  TEST_ASSERT_TRUE(s.contains(first));
  TEST_ASSERT_FALSE(s.contains(""));
  TEST_ASSERT_FALSE(s.contains("00000000000000000000000000000000"));
  for (int i = 2; i <= 5; ++i) { r[0] = i; s.add(r, t); }
  TEST_ASSERT_FALSE(s.contains(first));           // only four are kept
  TEST_ASSERT_TRUE(s.contains(t));
  s.remove(t);
  TEST_ASSERT_FALSE(s.contains(t));
  r[0] = 7; s.add(r, t); s.clear();
  TEST_ASSERT_FALSE(s.contains(t));

  webauth::Lockout l;
  for (int i = 0; i < 4; ++i) l.failed(1000);
  TEST_ASSERT_FALSE(l.locked(1000));
  l.failed(1000);
  TEST_ASSERT_TRUE(l.locked(1001));
  TEST_ASSERT_TRUE(l.locked(30999));
  TEST_ASSERT_FALSE(l.locked(31000));
  TEST_ASSERT_FALSE(l.locked(31001));
}

void test_battery() {
  TEST_ASSERT_EQUAL(0, batt::percent(3000));
  TEST_ASSERT_EQUAL(100, batt::percent(4200));
  TEST_ASSERT_EQUAL(50, batt::percent(3830));
  int last = 0;
  for (int mv = 2500; mv <= 4350; ++mv) {
    const int p = batt::percent(mv);
    TEST_ASSERT_TRUE(p >= last && p % 5 == 0);
    last = p;
  }
  TEST_ASSERT_EQUAL(0, batt::battery_mv(0, 1000));       // wire off
  TEST_ASSERT_EQUAL(0, batt::battery_mv(2400, 1000));
  TEST_ASSERT_EQUAL(0, batt::battery_mv(4400, 1000));
  TEST_ASSERT_EQUAL(3900, batt::battery_mv(3900, 1000));
  int cal = 1000;
  TEST_ASSERT_TRUE(batt::calibration(4.00f, 3900, cal));
  TEST_ASSERT_EQUAL(1026, cal);
  TEST_ASSERT_INT_WITHIN(2, 4000, batt::battery_mv(3900, cal));
  TEST_ASSERT_FALSE(batt::calibration(4.0f, 0, cal));      // no reading
  TEST_ASSERT_FALSE(batt::calibration(4.2f, 3000, cal));   // too far off
  TEST_ASSERT_FALSE(batt::calibration(12.0f, 3900, cal));
  TEST_ASSERT_EQUAL(1026, cal);
}

void test_dimmer() {
  util::Dimmer d;
  TEST_ASSERT_FALSE(d.update(false, 500000, 0));          // 0 = never
  TEST_ASSERT_FALSE(d.dimmed());
  d.update(true, 500001, 60000);
  d.update(false, 560001, 60000);
  TEST_ASSERT_TRUE(d.dimmed());
  TEST_ASSERT_FALSE(d.update(true, 570000, 60000));       // wakes, not passed on
  TEST_ASSERT_FALSE(d.dimmed());
  TEST_ASSERT_FALSE(d.update(true, 570100, 60000));       // still held
  d.update(false, 570130, 60000);                         // a short drop-out
  TEST_ASSERT_FALSE(d.update(true, 570160, 60000));
  d.update(false, 570200, 60000);
  d.update(false, 570300, 60000);                         // really released
  TEST_ASSERT_TRUE(d.update(true, 570400, 60000));        // next tap works
  d.update(false, 700000, 60000);
  TEST_ASSERT_TRUE(d.dimmed());
  d.update(false, 700010, 0);                             // turned off: wake
  TEST_ASSERT_FALSE(d.dimmed());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_symbols);
  RUN_TEST(test_refresh);
  RUN_TEST(test_decimal);
  RUN_TEST(test_limit);
  RUN_TEST(test_move);
  RUN_TEST(test_origin);
  RUN_TEST(test_cookie);
  RUN_TEST(test_sha256);
  RUN_TEST(test_password);
  RUN_TEST(test_sessions_and_lockout);
  RUN_TEST(test_battery);
  RUN_TEST(test_dimmer);
  return UNITY_END();
}
