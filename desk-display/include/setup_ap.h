#pragma once
// The password for the display's own setup Wi-Fi. Made fresh each time setup opens and shown
// on the screen, so nobody can read the key off the air with a password printed in the source.
#include <stddef.h>
#include <stdint.h>

#define JGL_AP_PASSWORD_LEN   10
// Lower-case letters and digits that can't be mistaken for each other on a small screen.
#define JGL_AP_PASSWORD_CHARS "abcdefghjkmnpqrstuvwxyz23456789"

// random: the hardware random number generator on the board (esp_random), a fake in tests.
// False, and nothing written, when out can't hold the whole password.
static inline bool jgl_make_ap_password(uint32_t (*random)(), char* out, size_t size) {
    if (size < JGL_AP_PASSWORD_LEN + 1) return false;
    static const char chars[] = JGL_AP_PASSWORD_CHARS;
    const uint32_t n = sizeof chars - 1;
    const uint32_t limit = UINT32_MAX - (UINT32_MAX % n);   // drop the uneven top so each is equally likely
    for (size_t i = 0; i < JGL_AP_PASSWORD_LEN; i++) {
        uint32_t r;
        do r = random(); while (r >= limit);
        out[i] = chars[r % n];
    }
    out[JGL_AP_PASSWORD_LEN] = 0;
    return true;
}
