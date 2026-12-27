#include <unity.h>

#include <math.h>
#include <string.h>

#include "util/interpolate.h"
#include "util/price_text.h"

void setUp() {}
void tearDown() {}

// ---- smooth_curve ----------------------------------------------------------

static void test_curve_goes_through_its_points() {
  const float in[] = {3.0f, 1.0f, 4.0f, 1.5f};
  float out[13] = {};
  util::smooth_curve(nullptr, in, 4, out, 13);
  for (int i = 0; i < 4; ++i) TEST_ASSERT_FLOAT_WITHIN(0.001f, in[i], out[i * 4]);
}

static void test_a_straight_line_stays_straight() {
  const float in[] = {0.0f, 1.0f, 2.0f, 3.0f};
  float out[7] = {};
  util::smooth_curve(nullptr, in, 4, out, 7);
  for (int i = 0; i < 7; ++i) TEST_ASSERT_FLOAT_WITHIN(0.001f, i * 0.5f, out[i]);
}

// The point of a monotone cubic: between two prices the curve never leaves
// their range. Other splines draw bumps that never happened.
static void check_no_overshoot(const float* x, const float* in, int n) {
  float out[200] = {};
  util::smooth_curve(x, in, n, out, 200);
  const float width = x ? x[n - 1] - x[0] : n - 1;
  for (int i = 0; i < 200; ++i) {
    const float at = (x ? x[0] : 0) + width * i / 199;
    int right = 1;
    while (right < n - 1 && (x ? x[right] : right) < at) ++right;
    TEST_ASSERT_TRUE(out[i] >= fminf(in[right - 1], in[right]) - 0.01f);
    TEST_ASSERT_TRUE(out[i] <= fmaxf(in[right - 1], in[right]) + 0.01f);
  }
}

static void test_no_overshoot() {
  const float rising[]  = {100.0f, 100.5f, 101.0f, 101.3f, 101.4f, 101.8f, 102.0f, 103.4f, 104.0f};
  const float falling[] = {200.0f, 198.5f, 197.0f, 196.8f, 195.0f, 194.0f, 193.5f, 192.0f};
  const float jumpy[]   = {100.0f, 140.0f, 139.0f, 60.0f, 61.0f, 61.0f, 180.0f, 100.0f};
  const float uneven[]  = {0.0f, 1.0f, 2.0f, 40.0f, 41.0f, 50.0f, 51.0f, 90.0f};
  check_no_overshoot(nullptr, rising, 9);
  check_no_overshoot(nullptr, falling, 8);
  check_no_overshoot(nullptr, jumpy, 8);
  check_no_overshoot(uneven, jumpy, 8);
}

// Points at 0, 1 and 4 hours: the middle of the drawing is hour 2, not the
// second point.
static void test_points_stand_at_their_own_time() {
  const float x[]  = {0.0f, 1.0f, 4.0f};
  const float in[] = {0.0f, 1.0f, 4.0f};
  float out[9] = {};
  util::smooth_curve(x, in, 3, out, 9);
  for (int i = 0; i < 9; ++i) TEST_ASSERT_FLOAT_WITHIN(0.001f, i * 0.5f, out[i]);
}

static void test_two_points() {
  const float in[] = {5.0f, 10.0f};
  float out[3] = {};
  util::smooth_curve(nullptr, in, 2, out, 3);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, out[0]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 7.5f, out[1]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 10.0f, out[2]);
}

static void test_the_most_points() {
  float in[util::MAX_CURVE_POINTS], out[140];
  for (int i = 0; i < util::MAX_CURVE_POINTS; ++i) in[i] = 50 + 10 * sinf(i * 0.7f);
  util::smooth_curve(nullptr, in, util::MAX_CURVE_POINTS, out, 140);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, in[0], out[0]);
  TEST_ASSERT_FLOAT_WITHIN(0.001f, in[util::MAX_CURVE_POINTS - 1], out[139]);
}

// ---- price_text --------------------------------------------------------------

static const char* price(float v) {
  static char s[16];
  util::format_price(s, sizeof(s), v);
  return s;
}

static void test_price_text() {
  TEST_ASSERT_EQUAL_STRING("193.20", price(193.2f));
  TEST_ASSERT_EQUAL_STRING("1,234.56", price(1234.56f));
  TEST_ASSERT_EQUAL_STRING("104,233", price(104233.12f));
  TEST_ASSERT_EQUAL_STRING("742,100", price(742100.f));
  TEST_ASSERT_EQUAL_STRING("1,000,000", price(1000000.f));
  TEST_ASSERT_EQUAL_STRING("0.0342", price(0.0342f));
  TEST_ASSERT_EQUAL_STRING("1.00", price(1.f));
  TEST_ASSERT_EQUAL_STRING("0.00", price(0.f));
}

static void test_number_text() {
  char s[16];
  util::format_number(s, sizeof(s), -1234.5f, 1);
  TEST_ASSERT_EQUAL_STRING("-1,234.5", s);
  util::format_number(s, sizeof(s), 999.999f, 2);
  TEST_ASSERT_EQUAL_STRING("1,000.00", s);
  // Too long for its buffer: cut off, not written past the end.
  char tiny[6];
  memset(tiny, 'x', sizeof(tiny));
  util::format_number(tiny, 5, 1234567.f, 2);
  TEST_ASSERT_TRUE(strlen(tiny) < 5);
  TEST_ASSERT_EQUAL_INT('x', tiny[5]);
}

// Every label must be the exact value of its line, and there are few of them.
static void test_axis_steps() {
  for (float range = 0.00001f; range < 3e6f; range *= 1.17f) {
    const util::AxisStep step = util::axis_step(range);
    TEST_ASSERT_TRUE(step.size > 0);
    TEST_ASSERT_TRUE(range / step.size <= 5.001f);
    TEST_ASSERT_TRUE(range / step.size >= 1.999f);
    const double shown = step.size * pow(10, step.decimals);
    TEST_ASSERT_TRUE(fabs(shown - round(shown)) < 0.001 * shown);
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_curve_goes_through_its_points);
  RUN_TEST(test_a_straight_line_stays_straight);
  RUN_TEST(test_no_overshoot);
  RUN_TEST(test_points_stand_at_their_own_time);
  RUN_TEST(test_two_points);
  RUN_TEST(test_the_most_points);
  RUN_TEST(test_price_text);
  RUN_TEST(test_number_text);
  RUN_TEST(test_axis_steps);
  return UNITY_END();
}
