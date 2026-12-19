#include <unity.h>
#include "hms.h"

static void check(int64_t s, const char* want) {
    char b[24];
    jgl_format_hms(s, b, sizeof b);
    TEST_ASSERT_EQUAL_STRING(want, b);
}
void setUp() {}
void tearDown() {}
static void test_values() {
    check(0, "0:00:00");
    check(59, "0:00:59");
    check(60, "0:01:00");
    check(3599, "0:59:59");
    check(3600, "1:00:00");
    check(36000 + 61, "10:01:01");
    check(100 * 3600, "100:00:00");
}
static void test_negative_is_zero() { check(-5, "0:00:00"); }
int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_values);
    RUN_TEST(test_negative_is_zero);
    return UNITY_END();
}
