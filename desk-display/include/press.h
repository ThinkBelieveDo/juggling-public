#pragma once
// What a hold on the touch pad means, host-testable (see test/test_press).
// A brush does nothing; a short hold acts when you LET GO; a long hold opens setup.
// Between the two, letting go cancels, so reaching for setup never touches the timer.
// Every action needs a release. A pad that reads "held" forever is a bad reading, not a
// finger, so after JGL_PRESS_STUCK_MS it is ignored and the idle level is learned again.
#include <stdint.h>

#define JGL_PRESS_ACT_MS     500u
#define JGL_PRESS_LIFT_MS    150u     // a finger's reading flickers: gone for this long = let go
#define JGL_PRESS_CANCEL_MS  2500u
#define JGL_PRESS_STUCK_MS   12000u

enum class Hold : uint8_t { None, Act, Cancel, Setup };

static inline Hold jgl_hold(uint32_t heldMs, uint32_t setupMs) {
    if (heldMs >= setupMs) return Hold::Setup;
    if (heldMs >= JGL_PRESS_CANCEL_MS) return Hold::Cancel;
    return heldMs >= JGL_PRESS_ACT_MS ? Hold::Act : Hold::None;
}

// The reading drops when touched. The idle level differs per unit and drifts, so follow it.
// It only ever moves part of the way: one wild reading must not raise it enough to make
// an untouched pad look held.
struct Pad {
    float idle = 0;
    uint32_t downSince = 0;   // 0 = not touched
    uint32_t lastDown = 0;
};

struct PadEvent {
    uint32_t heldMs = 0;      // how long it has been held so far, or was held when released
    bool down = false;
    bool released = false;    // true once, on letting go
    bool pressed = false;     // true once, on touch-down
};

static inline PadEvent jgl_pad(Pad& p, uint32_t reading, uint32_t nowMs, uint32_t ratio) {
    PadEvent e;
    if (p.idle == 0) p.idle = (float)reading;
    // Once held, it takes a reading most of the way back to idle to count as a lift.
    const float limit = p.downSince ? (100 + ratio) / 2.0f : (float)ratio;
    const bool low = reading < p.idle * limit / 100;
    if (low || (p.downSince && nowMs - p.lastDown < JGL_PRESS_LIFT_MS)) {
        if (!p.downSince) {
            p.downSince = nowMs ? nowMs : 1;
            e.pressed = true;
        }
        if (low) p.lastDown = nowMs;
        e.heldMs = nowMs - p.downSince;
        if (e.heldMs >= JGL_PRESS_STUCK_MS) {
            p = Pad{(float)reading, 0, 0};
            return PadEvent{};
        }
        e.down = true;
        return e;
    }
    if (p.downSince) {
        e.heldMs = p.lastDown - p.downSince;
        e.released = true;
        p.downSince = 0;
    }
    p.idle += ((float)reading - p.idle) * (reading > p.idle ? 0.1f : 0.02f);
    return e;
}

static inline uint32_t jgl_median3(uint32_t a, uint32_t b, uint32_t c) {
    if (a > b) { const uint32_t t = a; a = b; b = t; }
    return c < a ? a : c > b ? b : c;
}
