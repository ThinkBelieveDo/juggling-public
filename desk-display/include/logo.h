#pragma once
// The full Juggling mark: clock + briefcase + clipboard + chart, the same drawing as the Juggling
// logo (a 100x100 view box), with the hands moving as in the animated logo on getjuggling.com:
// a working day, 6am to 5pm. Drawn from shapes with smooth edges, so it works at any size and
// needs no image files. Only the hands move, so an animation frame redraws just the face
// (jgl_logo_face), never the whole logo.
#include <math.h>
#include <stdint.h>

// The part of the view box that is shown: the mark's bounds plus a small margin.
constexpr float JGL_LOGO_X0 = 4, JGL_LOGO_Y0 = -1, JGL_LOGO_SPAN = 92;

struct LogoInks { uint32_t clock, minuteHand, hourHand, briefcase, clipboard, chart; };   // 0xRRGGBB
// The app's inks are too dark for our dark screens, so these are lighter shades of the same hues.
constexpr LogoInks JGL_LOGO_ON_DARK = {0x818cf8, 0xe5e7eb, 0xffffff, 0x38bdf8, 0x34d399, 0xfbbf24};

struct LogoFace { int x, y, side; };

// The square that holds the hands, in pixels of a logo drawn `size` wide.
static inline LogoFace jgl_logo_face(int size) {
    const float s = size / JGL_LOGO_SPAN;
    const int x = (int)floorf((50 - 23 - JGL_LOGO_X0) * s), y = (int)floorf((50 - 23 - JGL_LOGO_Y0) * s);
    return {x, y, (int)ceilf(46 * s) + 1};
}

struct LogoHands { float minute, hour; };   // degrees clockwise from 12
constexpr LogoHands JGL_LOGO_REST = {0, 150};   // 5 o'clock, done for the day

// 6:00 to 17:00 every dayMs, over and over: the minute hand goes round 11 times meanwhile.
static inline LogoHands jgl_logo_hands(uint32_t ms, uint32_t dayMs) {
    const float hours = 11.0f * (ms % dayMs) / dayMs, hour = 180 + 30 * hours;
    return {360 * (hours - floorf(hours)), hour < 360 ? hour : hour - 360};
}

namespace jgl_logo_detail {
// Squared distance to a hand from the centre to (bx, by); invLen = 1 / length squared.
static inline float hand2(float px, float py, float bx, float by, float invLen) {
    float t = (px * bx + py * by) * invLen;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float x = px - t * bx, y = py - t * by;
    return x * x + y * y;
}
static inline float segment(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay, len = dx * dx + dy * dy;
    float t = len > 0 ? ((px - ax) * dx + (py - ay) * dy) / len : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    const float x = px - ax - t * dx, y = py - ay - t * dy;
    return sqrtf(x * x + y * y);
}
// Distance to the outline of a rounded box (centre, half size, corner radius).
static inline float box(float px, float py, float cx, float cy, float hw, float hh, float r) {
    const float x = fabsf(px - cx) - hw + r, y = fabsf(py - cy) - hh + r;
    const float ox = x > 0 ? x : 0, oy = y > 0 ? y : 0, in = x > y ? x : y;
    return fabsf(sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r);
}
struct Pixel {
    float r, g, b, scale;
    // distance: to the middle of the stroke, in view box units; half: half the stroke width.
    void ink(uint32_t c, float distance, float half) {
        float k = (half - distance) * scale + 0.5f;
        if (k <= 0) return;
        if (k > 1) k = 1;
        r += ((c >> 16 & 255) - r) * k;
        g += ((c >> 8 & 255) - g) * k;
        b += ((c & 255) - b) * k;
    }
};
}  // namespace jgl_logo_detail

// Draws the w x h window at (x0, y0) of a logo `size` pixels wide into out (RGB565).
static inline void jgl_logo_render(uint16_t* out, int size, int x0, int y0, int w, int h,
                                   const LogoInks& c, uint16_t bg, LogoHands hands) {
    using namespace jgl_logo_detail;
    const float scale = size / JGL_LOGO_SPAN, unit = 1 / scale, rad = 0.01745329252f;
    const float mx = 20 * sinf(hands.minute * rad), my = -20 * cosf(hands.minute * rad);
    const float hx = 12 * sinf(hands.hour * rad), hy = -12 * cosf(hands.hour * rad);
    const float reachM = (2.5f + unit) * (2.5f + unit), reachH = (3 + unit) * (3 + unit);   // beyond: no ink at all
    const float br = (bg >> 11) * 255.0f / 31, bgG = (bg >> 5 & 63) * 255.0f / 63, bb = (bg & 31) * 255.0f / 31;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        const float x = (x0 + i + 0.5f) * unit + JGL_LOGO_X0, y = (y0 + j + 0.5f) * unit + JGL_LOGO_Y0;
        Pixel p = {br, bgG, bb, scale};
        const float fx = x - 50, fy = y - 50, fromCentre = sqrtf(fx * fx + fy * fy);
        if (fromCentre < 30) {
            p.ink(c.clock, fabsf(fromCentre - 26), 3);
            const float m2 = hand2(fx, fy, mx, my, 1.0f / 400), h2 = hand2(fx, fy, hx, hy, 1.0f / 144);
            if (m2 < reachM) p.ink(c.minuteHand, sqrtf(m2), 2.5f);
            if (h2 < reachH) p.ink(c.hourHand, sqrtf(h2), 3);
            p.ink(c.clock, fromCentre, 5);
        }
        if (y < 22) {                                             // briefcase, at (50, 9)
            const float u = x - 50, v = y - 9;
            p.ink(c.briefcase, box(u, v, 0, 2.5f, 8, 5.5f, 2), 1.5f);
            const float handle = fminf(segment(fabsf(u), v, 3, -3, 3, -5),
                                 fminf(segment(fabsf(u), v, 3, -5, 1.5f, -6.5f), segment(fabsf(u), v, 0, -6.5f, 1.5f, -6.5f)));
            p.ink(c.briefcase, handle, 1.5f);
        } else if (y > 66 && x < 40) {                            // clipboard, at (16, 80)
            const float u = x - 16, v = y - 80;
            p.ink(c.clipboard, box(u, v, -1, 0, 7, 8, 1.5f), 1.5f);
            p.ink(c.clipboard, fminf(segment(u, v, -4.5f, -2, -2, 0.5f), segment(u, v, -2, 0.5f, 2.5f, -4.5f)), 1.5f);
        } else if (y > 66 && x > 60) {                            // chart, at (84, 80)
            const float u = x - 84, v = y - 80;
            p.ink(c.chart, fminf(segment(u, v, -7, 5, -2, -1), fminf(segment(u, v, -2, -1, 2, 1), segment(u, v, 2, 1, 7, -5))), 1.75f);
            p.ink(c.chart, sqrtf((u - 7) * (u - 7) + (v + 5) * (v + 5)), 3);
        }
        out[j * w + i] = (uint16_t)((int)(p.r * (31.0f / 255) + 0.5f) << 11 | (int)(p.g * (63.0f / 255) + 0.5f) << 5 | (int)(p.b * (31.0f / 255) + 0.5f));
    }
}
