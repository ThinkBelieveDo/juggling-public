#pragma once
// A phone knows its zone by name ("Pacific/Auckland"); the chip's clock needs the rule behind it.
#include <string.h>

#include "zones.h"

// The rule for a zone name, or nullptr when we don't know it.
static inline const char* jgl_zone_rule(const char* name) {
    const size_t n = name ? strlen(name) : 0;
    if (!n || strchr(name, ' ')) return nullptr;
    for (const ZoneRule& z : JGL_ZONES)
        for (const char* p = z.names; (p = strstr(p, name)); p += n)
            if ((p == z.names || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return z.rule;
    return nullptr;
}
