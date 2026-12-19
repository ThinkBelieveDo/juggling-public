#include <unity.h>
#include "iso8601.h"

void setUp() {}
void tearDown() {}

static int64_t parse_ok(const char* s) {
    int64_t t = 0;
    TEST_ASSERT_TRUE_MESSAGE(jgl_parse_iso8601(s, &t), s);
    return t;
}

void test_epoch() { TEST_ASSERT_EQUAL_INT64(0, parse_ok("1970-01-01T00:00:00Z")); }

// The shape the API returns: milliseconds and an offset.
void test_api_shape_with_offset_and_millis() {
    // 2026-12-07T10:54:14+13:00 == 2026-12-06T21:54:14Z == 1796594054
    TEST_ASSERT_EQUAL_INT64(1796594054, parse_ok("2026-12-07T10:54:14.163+13:00"));
}

void test_same_instant_three_ways() {
    int64_t z = parse_ok("2026-12-06T21:54:14Z");
    TEST_ASSERT_EQUAL_INT64(z, parse_ok("2026-12-07T10:54:14+13:00"));
    TEST_ASSERT_EQUAL_INT64(z, parse_ok("2026-12-06T16:54:14-05:00"));
}

void test_leap_day() {
    TEST_ASSERT_EQUAL_INT64(parse_ok("2028-03-01T00:00:00Z") - 86400, parse_ok("2028-02-29T00:00:00Z"));
}

void test_rejects_missing_zone() {
    int64_t t;
    TEST_ASSERT_FALSE(jgl_parse_iso8601("2026-12-07T10:54:14", &t));
    TEST_ASSERT_FALSE(jgl_parse_iso8601("2026-12-07T10:54:14.163", &t));
}

void test_rejects_garbage() {
    int64_t t;
    TEST_ASSERT_FALSE(jgl_parse_iso8601("", &t));
    TEST_ASSERT_FALSE(jgl_parse_iso8601(nullptr, &t));
    TEST_ASSERT_FALSE(jgl_parse_iso8601("2026-13-07T10:54:14Z", &t));
    TEST_ASSERT_FALSE(jgl_parse_iso8601("2026-12-07T10:54:14+1300", &t));
    TEST_ASSERT_FALSE(jgl_parse_iso8601("2026-12-07T10:54:14Zjunk", &t));
    TEST_ASSERT_FALSE(jgl_parse_iso8601("2026-12-07T10:54:14.Z", &t));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_epoch);
    RUN_TEST(test_api_shape_with_offset_and_millis);
    RUN_TEST(test_same_instant_three_ways);
    RUN_TEST(test_leap_day);
    RUN_TEST(test_rejects_missing_zone);
    RUN_TEST(test_rejects_garbage);
    return UNITY_END();
}
