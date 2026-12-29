#include <unity.h>
#include "recovery.h"
void setUp() {}
void tearDown() {}

// Three checks in a row that got nowhere restart the Wi-Fi, then the count starts again.
static void test_rejoin_every_third_failure() {
    uint8_t n = 0;
    TEST_ASSERT_FALSE(jgl_rejoin_due(&n, false));
    TEST_ASSERT_FALSE(jgl_rejoin_due(&n, false));
    TEST_ASSERT_TRUE(jgl_rejoin_due(&n, false));
    TEST_ASSERT_FALSE(jgl_rejoin_due(&n, false));
    TEST_ASSERT_FALSE(jgl_rejoin_due(&n, false));
    TEST_ASSERT_TRUE(jgl_rejoin_due(&n, false));
}
// A check that worked in between starts the count again.
static void test_a_good_check_resets_the_rejoin_count() {
    uint8_t n = 0;
    jgl_rejoin_due(&n, false);
    jgl_rejoin_due(&n, false);
    TEST_ASSERT_FALSE(jgl_rejoin_due(&n, true));
    TEST_ASSERT_FALSE(jgl_rejoin_due(&n, false));
    TEST_ASSERT_TRUE(jgl_rejoin_due(&n, false));
}
// Fifteen minutes without hearing from Juggling restarts the board, not a moment before.
static void test_restart_after_fifteen_quiet_minutes() {
    TEST_ASSERT_EQUAL_UINT32(15u * 60u * 1000u, JGL_RESTART_AFTER_MS);
    TEST_ASSERT_FALSE(jgl_restart_due(1000 + JGL_RESTART_AFTER_MS - 1, 1000));
    TEST_ASSERT_TRUE(jgl_restart_due(1000 + JGL_RESTART_AFTER_MS, 1000));
}
// millis() wraps after 49.7 days; the quiet time must still be measured correctly across it.
static void test_restart_rule_survives_millis_wrapping() {
    const uint32_t heard = 0xFFFFFFFFu - 60000u;                  // a minute before the wrap
    TEST_ASSERT_FALSE(jgl_restart_due(heard + 120000u, heard));    // two minutes later, wrapped
    TEST_ASSERT_TRUE(jgl_restart_due(heard + JGL_RESTART_AFTER_MS, heard));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_rejoin_every_third_failure);
    RUN_TEST(test_a_good_check_resets_the_rejoin_count);
    RUN_TEST(test_restart_after_fifteen_quiet_minutes);
    RUN_TEST(test_restart_rule_survives_millis_wrapping);
    return UNITY_END();
}
