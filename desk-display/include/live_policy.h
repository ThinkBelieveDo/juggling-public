#pragma once
// Pure rules for the live connection, host-testable (see test/test_live_policy).
// This is the reference client: whatever it does, integrations copy.
#include <stdint.h>

#define JGL_LIVE_BACKOFF_MIN_MS 2000u
#define JGL_LIVE_BACKOFF_MAX_MS 120000u
#define JGL_LIVE_HEALTHY_MS     60000u   // lasted this long = it worked; the drop was planned or a deploy

// How long to wait before the next attempt. upMs: how long the last connection lasted
// (0 = never connected). retryAfterS: the server's Retry-After (0 = none).
static inline uint32_t jgl_live_wait_ms(uint32_t* backoffMs, uint32_t upMs, uint32_t retryAfterS, uint32_t rnd) {
    uint32_t wait;
    if (upMs >= JGL_LIVE_HEALTHY_MS) {
        *backoffMs = JGL_LIVE_BACKOFF_MIN_MS;
        wait = 500 + rnd % 10001;                          // 0.5-10.5 s: a fleet must not return in step
    } else {
        const uint32_t b = *backoffMs;
        wait = b / 2 + rnd % (b + 1);                      // 0.5x-1.5x
        *backoffMs = b >= JGL_LIVE_BACKOFF_MAX_MS / 2 ? JGL_LIVE_BACKOFF_MAX_MS : b * 2;
    }
    if (retryAfterS > 3600) retryAfterS = 3600;
    return wait < retryAfterS * 1000 ? retryAfterS * 1000 + rnd % 5000 : wait;
}

// Seconds between plain reads: a slow safety net while live, the owner's setting while not.
static inline uint32_t jgl_poll_interval_s(bool live, uint32_t pollS, uint32_t safetyS) {
    return live && safetyS > pollS ? safetyS : pollS;
}
