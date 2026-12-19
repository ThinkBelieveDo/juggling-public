#include <unity.h>
#include <stdlib.h>
#include <time.h>
#include "timezone.h"
void setUp() {}
void tearDown() {}
static void at(const char* zone, time_t t, const char* want) {
    const char* rule = jgl_zone_rule(zone);
    TEST_ASSERT_NOT_NULL_MESSAGE(rule, zone);
    setenv("TZ", rule, 1);
    tzset();
    char got[8];
    strftime(got, sizeof got, "%H:%M", localtime(&t));
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want, got, zone);
}
static const time_t JAN = 1768478400, JUL = 1784116800;   // 2026-01-15 and 2026-07-15, 12:00 UTC
static void test_summer_and_winter() {
    at("Pacific/Auckland", JAN, "01:00"); at("Pacific/Auckland", JUL, "00:00");
    at("Europe/London", JAN, "12:00");    at("Europe/London", JUL, "13:00");
    at("America/New_York", JAN, "07:00"); at("America/New_York", JUL, "08:00");
    at("Australia/Brisbane", JAN, "22:00"); at("Australia/Brisbane", JUL, "22:00");
    at("Europe/Dublin", JAN, "12:00");    at("Europe/Dublin", JUL, "13:00");
}
static void test_half_hours_and_old_names() {
    at("Asia/Kolkata", JAN, "17:30");
    at("Asia/Calcutta", JAN, "17:30");    // what some phones still report
    at("America/Argentina/Buenos_Aires", JAN, "09:00");
    at("UTC", JAN, "12:00");
}
static void test_unknown_names_are_refused() {
    TEST_ASSERT_NULL(jgl_zone_rule(""));
    TEST_ASSERT_NULL(jgl_zone_rule(nullptr));
    TEST_ASSERT_NULL(jgl_zone_rule("Auckland"));
    TEST_ASSERT_NULL(jgl_zone_rule("Pacific/Auck"));
    TEST_ASSERT_NULL(jgl_zone_rule("Asia/Kolkata Asia/Colombo"));
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_summer_and_winter);
    RUN_TEST(test_half_hours_and_old_names);
    RUN_TEST(test_unknown_names_are_refused);
    return UNITY_END();
}
