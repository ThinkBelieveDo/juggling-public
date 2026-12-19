#include <unity.h>
#include "live_policy.h"
void setUp() {}
void tearDown() {}

// A connection that lasted was ended on purpose (lifetime) or by a deploy: come back
// soon, but spread out, and forget any earlier backoff.
static void test_healthy_drop_returns_soon_and_resets() {
    uint32_t backoff = 64000;
    TEST_ASSERT_EQUAL_UINT32(500, jgl_live_wait_ms(&backoff, 900000, 0, 0));
    TEST_ASSERT_EQUAL_UINT32(2000, backoff);
    for (uint32_t r = 0; r < 100000; r += 977) {
        uint32_t b = 2000, w = jgl_live_wait_ms(&b, 60000, 0, r);
        TEST_ASSERT_TRUE(w >= 500 && w <= 10500);
    }
}
static void test_failures_back_off_to_the_cap() {
    uint32_t backoff = 2000, rnd = 0;   // rnd 0 = the shortest wait, half the backoff
    const uint32_t want[] = {1000, 2000, 4000, 8000, 16000, 32000, 60000, 60000};
    for (uint32_t w : want) TEST_ASSERT_EQUAL_UINT32(w, jgl_live_wait_ms(&backoff, 0, 0, rnd));
}
static void test_jitter_stays_between_half_and_one_and_a_half() {
    for (uint32_t r = 0; r < 100000; r += 977) {
        uint32_t b = 8000, w = jgl_live_wait_ms(&b, 0, 0, r);
        TEST_ASSERT_TRUE(w >= 4000 && w <= 12000);
    }
}
// Connecting and dropping straight away must not count as healthy, or it would loop fast.
static void test_short_connection_still_backs_off() {
    uint32_t backoff = 2000;
    jgl_live_wait_ms(&backoff, 59999, 0, 0);
    TEST_ASSERT_EQUAL_UINT32(4000, backoff);
}
static void test_retry_after_is_a_minimum() {
    uint32_t backoff = 2000;
    TEST_ASSERT_TRUE(jgl_live_wait_ms(&backoff, 0, 30, 0) >= 30000);
    uint32_t big = 2000;
    TEST_ASSERT_TRUE(jgl_live_wait_ms(&big, 0, 4000000000u, 0) <= 3600000u + 120000u);
}
static void test_poll_interval() {
    TEST_ASSERT_EQUAL_UINT32(300, jgl_poll_interval_s(true, 15, 300));
    TEST_ASSERT_EQUAL_UINT32(15, jgl_poll_interval_s(false, 15, 300));
    TEST_ASSERT_EQUAL_UINT32(600, jgl_poll_interval_s(true, 600, 300));   // never faster than the owner asked
}
int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_healthy_drop_returns_soon_and_resets);
    RUN_TEST(test_failures_back_off_to_the_cap);
    RUN_TEST(test_jitter_stays_between_half_and_one_and_a_half);
    RUN_TEST(test_short_connection_still_backs_off);
    RUN_TEST(test_retry_after_is_a_minimum);
    RUN_TEST(test_poll_interval);
    return UNITY_END();
}
