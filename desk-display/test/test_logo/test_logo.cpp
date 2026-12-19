#include <unity.h>
#include <string.h>
#include "logo.h"
void setUp() {}
void tearDown() {}
static const uint16_t BG = 0x09e5;
static uint16_t a[60 * 60], b[60 * 60];
static void full(uint16_t* out, LogoHands h) { jgl_logo_render(out, 60, 0, 0, 60, 60, JGL_LOGO_ON_DARK, BG, h); }

static void test_the_corners_are_background() {
    full(a, JGL_LOGO_REST);
    TEST_ASSERT_EQUAL_HEX16(BG, a[0]);
    TEST_ASSERT_EQUAL_HEX16(BG, a[59]);
}
// Only the small face window is redrawn per frame, so nothing outside it may move.
static void test_turning_changes_only_the_face() {
    const LogoFace f = jgl_logo_face(60);
    full(a, JGL_LOGO_REST);
    full(b, {130, 250});
    int inside = 0;
    for (int y = 0; y < 60; y++) for (int x = 0; x < 60; x++) {
        if (a[y * 60 + x] == b[y * 60 + x]) continue;
        inside++;
        TEST_ASSERT_TRUE(x >= f.x && x < f.x + f.side && y >= f.y && y < f.y + f.side);
    }
    TEST_ASSERT_GREATER_THAN(20, inside);
}
static void test_the_face_window_matches_the_full_picture() {
    const LogoFace f = jgl_logo_face(60);
    full(a, {75, 200});
    jgl_logo_render(b, 60, f.x, f.y, f.side, f.side, JGL_LOGO_ON_DARK, BG, {75, 200});
    for (int y = 0; y < f.side; y++)
        TEST_ASSERT_EQUAL_MEMORY(&a[(f.y + y) * 60 + f.x], &b[y * f.side], f.side * 2);
}
static void hands(float minute, float hour, uint32_t ms) {
    const LogoHands h = jgl_logo_hands(ms, 9000);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, minute, h.minute);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, hour, h.hour);
}
// As in the animated logo: 6am to 5pm in 9 s. Minute hand 0 -> 3960 degrees, hour hand 180 -> 510.
static void test_a_working_day_passes_like_the_svg() {
    hands(0, 180, 0);                 // 6:00
    hands(180, 195, 9000 / 22);       // 6:30
    hands(180, 345, 4500);            // 11:30
    hands(0, 180, 9000);              // and round again
    const LogoHands end = jgl_logo_hands(8999, 9000);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 150, end.hour);
    TEST_ASSERT_FLOAT_WITHIN(1, 360, end.minute);
}
static void test_rest_is_five_o_clock() {
    TEST_ASSERT_EQUAL_FLOAT(0, JGL_LOGO_REST.minute);
    TEST_ASSERT_EQUAL_FLOAT(150, JGL_LOGO_REST.hour);
}
static void test_all_four_parts_are_drawn() {
    full(a, JGL_LOGO_REST);
    const struct { float x, y; } at[] = {{50, 19}, {50, 6}, {9, 80}, {91, 75}};   // clock ring (24 = its edge), briefcase, clipboard, chart
    for (auto p : at) {
        const int x = (int)((p.x - JGL_LOGO_X0) * 60 / JGL_LOGO_SPAN), y = (int)((p.y - JGL_LOGO_Y0) * 60 / JGL_LOGO_SPAN);
        bool ink = false;
        for (int dy = -3; dy <= 3; dy++) for (int dx = -3; dx <= 3; dx++) {
            const int xx = x + dx, yy = y + dy;
            if (xx >= 0 && xx < 60 && yy >= 0 && yy < 60 && a[yy * 60 + xx] != BG) ink = true;
        }
        TEST_ASSERT_TRUE(ink);
    }
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_corners_are_background);
    RUN_TEST(test_turning_changes_only_the_face);
    RUN_TEST(test_the_face_window_matches_the_full_picture);
    RUN_TEST(test_a_working_day_passes_like_the_svg);
    RUN_TEST(test_rest_is_five_o_clock);
    RUN_TEST(test_all_four_parts_are_drawn);
    return UNITY_END();
}
