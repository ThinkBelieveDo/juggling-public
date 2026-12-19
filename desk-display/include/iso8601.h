#pragma once
// Pure ISO-8601 timestamp parsing, host-testable (see test/test_iso8601).
// The API sends started_at with an explicit offset, e.g. "2026-12-07T10:54:14.163+13:00".
// A timestamp WITHOUT Z or an offset is rejected rather than guessed: a wrong
// guess silently shifts every elapsed time by hours.
#include <stdint.h>
#include <stdbool.h>

// Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's algorithm).
static inline int64_t jgl_days_from_civil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

static inline bool jgl_digits(const char* s, int n, int* out) {
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

// "YYYY-MM-DDTHH:MM:SS[.fraction](Z|+HH:MM|-HH:MM)" -> Unix seconds (UTC).
static inline bool jgl_parse_iso8601(const char* s, int64_t* out) {
    if (!s) return false;
    int Y, M, D, h, m, sec;
    if (!jgl_digits(s, 4, &Y) || s[4] != '-' || !jgl_digits(s + 5, 2, &M) || s[7] != '-' ||
        !jgl_digits(s + 8, 2, &D) || (s[10] != 'T' && s[10] != ' ') ||
        !jgl_digits(s + 11, 2, &h) || s[13] != ':' || !jgl_digits(s + 14, 2, &m) || s[16] != ':' ||
        !jgl_digits(s + 17, 2, &sec))
        return false;
    if (M < 1 || M > 12 || D < 1 || D > 31 || h > 23 || m > 59 || sec > 60) return false;
    const char* p = s + 19;
    if (*p == '.') {                       // fractional seconds: skip, at least one digit
        p++;
        if (*p < '0' || *p > '9') return false;
        while (*p >= '0' && *p <= '9') p++;
    }
    int offset = 0;
    if (*p == 'Z') {
        p++;
    } else if (*p == '+' || *p == '-') {
        int oh, om;
        if (!jgl_digits(p + 1, 2, &oh) || p[3] != ':' || !jgl_digits(p + 4, 2, &om) || oh > 14 || om > 59)
            return false;
        offset = (oh * 3600 + om * 60) * (*p == '-' ? -1 : 1);
        p += 6;
    } else {
        return false;                      // no zone information: refuse to guess
    }
    if (*p != '\0') return false;
    *out = jgl_days_from_civil(Y, (unsigned)M, (unsigned)D) * 86400 + h * 3600 + m * 60 + sec - offset;
    return true;
}
