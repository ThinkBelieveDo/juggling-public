#pragma once
// Pure elapsed-time formatting, host-testable (see test/test_hms).
#include <stdint.h>
#include <stdio.h>
#include <stddef.h>

// Seconds -> "H:MM:SS". Negative (clock slightly behind the server) shows as zero.
static inline void jgl_format_hms(int64_t seconds, char* out, size_t n) {
    if (seconds < 0) seconds = 0;
    snprintf(out, n, "%lld:%02d:%02d", (long long)(seconds / 3600), (int)(seconds % 3600 / 60), (int)(seconds % 60));
}
