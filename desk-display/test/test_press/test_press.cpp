#include <unity.h>
#include "press.h"
void setUp() {}
void tearDown() {}
static void is(Hold want, uint32_t ms) { TEST_ASSERT_EQUAL((int)want, (int)jgl_hold(ms, 5000)); }
static void test_a_brush_does_nothing() { is(Hold::None, 0); is(Hold::None, 150); is(Hold::None, 499); }
static void test_a_short_hold_acts() { is(Hold::Act, 500); is(Hold::Act, 2499); }
static void test_letting_go_before_setup_cancels() { is(Hold::Cancel, 2500); is(Hold::Cancel, 4999); }
static void test_a_long_hold_is_setup() { is(Hold::Setup, 5000); is(Hold::Setup, 60000); }
static void run(Pad& p, uint32_t reading, uint32_t from, uint32_t to, int* releases, uint32_t* held) {
    for (uint32_t t = from; t < to; t += 25) {
        const PadEvent e = jgl_pad(p, reading, t, 85);
        if (e.released) { (*releases)++; *held = e.heldMs; }
    }
}
static void test_a_real_press_is_one_release() {
    Pad p; int n = 0; uint32_t held = 0;
    run(p, 1700, 1000, 3000, &n, &held);
    run(p, 1000, 3000, 4000, &n, &held);
    run(p, 1700, 4000, 6000, &n, &held);
    TEST_ASSERT_EQUAL(1, n);
    TEST_ASSERT_EQUAL((int)Hold::Act, (int)jgl_hold(held, 5000));
}
// The old code jumped the idle level to any higher reading, so this looked held for ever.
static void test_one_wild_reading_does_not_look_held() {
    Pad p; int n = 0; uint32_t held = 0;
    run(p, 1700, 1000, 3000, &n, &held);
    jgl_pad(p, 4000, 3000, 85);
    run(p, 1700, 3025, 20000, &n, &held);
    TEST_ASSERT_EQUAL(0, n);
}
// Seen on the real board: 944 under a finger, then 1601 for one sample 25 ms later.
static void test_a_flickering_finger_is_one_press() {
    Pad p; int n = 0; uint32_t held = 0;
    run(p, 1693, 1000, 3000, &n, &held);
    for (uint32_t t = 3000; t < 4000; t += 100) {
        run(p, 944, t, t + 25, &n, &held);
        run(p, 1601, t + 25, t + 100, &n, &held);
    }
    TEST_ASSERT_EQUAL(0, n);
    run(p, 1693, 4000, 5000, &n, &held);
    TEST_ASSERT_EQUAL(1, n);
    TEST_ASSERT_EQUAL((int)Hold::Act, (int)jgl_hold(held, 5000));
}
static void test_a_stuck_pad_never_acts_and_recovers() {
    Pad p; int n = 0; uint32_t held = 0;
    run(p, 1700, 1000, 3000, &n, &held);
    run(p, 1200, 3000, 60000, &n, &held);      // the level moved for good
    TEST_ASSERT_EQUAL(0, n);
    run(p, 700, 60000, 61000, &n, &held);      // and a real press still works there
    run(p, 1200, 61000, 62000, &n, &held);
    TEST_ASSERT_EQUAL(1, n);
}
static void test_powering_up_under_a_finger_recovers() {
    Pad p; int n = 0; uint32_t held = 0;
    run(p, 1000, 1000, 3000, &n, &held);
    run(p, 1700, 3000, 6000, &n, &held);
    run(p, 1000, 6000, 7000, &n, &held);
    run(p, 1700, 7000, 8000, &n, &held);
    TEST_ASSERT_EQUAL(1, n);
}
static void test_median_drops_the_odd_one_out() {
    TEST_ASSERT_EQUAL_UINT32(5, jgl_median3(5, 5, 900));
    TEST_ASSERT_EQUAL_UINT32(5, jgl_median3(900, 5, 1));
    TEST_ASSERT_EQUAL_UINT32(5, jgl_median3(1, 900, 5));
}
int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_a_brush_does_nothing);
    RUN_TEST(test_a_short_hold_acts);
    RUN_TEST(test_letting_go_before_setup_cancels);
    RUN_TEST(test_a_long_hold_is_setup);
    RUN_TEST(test_a_real_press_is_one_release);
    RUN_TEST(test_one_wild_reading_does_not_look_held);
    RUN_TEST(test_a_flickering_finger_is_one_press);
    RUN_TEST(test_a_stuck_pad_never_acts_and_recovers);
    RUN_TEST(test_powering_up_under_a_finger_recovers);
    RUN_TEST(test_median_drops_the_odd_one_out);
    return UNITY_END();
}
