#pragma once
// When the display gives its network a kick. Pure rules, host-tested (test/test_recovery).
#include <stdint.h>

#define JGL_REJOIN_AFTER_FAILURES 3
#define JGL_RESTART_AFTER_MS (15u * 60u * 1000u)

// Wi-Fi can go on saying "connected" after the link stops carrying anything, so the radio is
// restarted after this many checks in a row got nowhere. checkWorkedSince: a check succeeded
// since the last call. Returns true when it is time to restart the radio.
static inline bool jgl_rejoin_due(uint8_t* unreachable, bool checkWorkedSince) {
    if (checkWorkedSince) *unreachable = 0;
    if (++*unreachable < JGL_REJOIN_AFTER_FAILURES) return false;
    *unreachable = 0;
    return true;
}

// The last resort: restart the whole board when Juggling hasn't answered for 15 minutes.
// lastHeardMs is when the server last answered anything (any HTTP status counts: a refused
// key is an answer, and restarting can't fix it). Unsigned subtraction survives millis() wrapping.
static inline bool jgl_restart_due(uint32_t nowMs, uint32_t lastHeardMs) {
    return nowMs - lastHeardMs >= JGL_RESTART_AFTER_MS;
}
