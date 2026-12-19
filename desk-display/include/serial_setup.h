#pragma once
// Setup over the USB cable, from the guide page at getjuggling.com/docs/desk-display, which
// speaks the other end in the browser (Web Serial).
//
//   page  -> JGL:HELLO                     board -> JGL:READY 2
//   page  -> JGL:SET {"ssid","pass","key","zone","host"}   ("host" optional: left out = keep)
//                                          board -> JGL:OK (then restarts) or JGL:ERR <field>
//                                          (host_key: a new server needs the key again)
//   page  -> JGL:SCAN  (protocol 2)        board -> JGL:NET {"ssid","rssi","open"} per network,
//                                                   then JGL:NETS <count>
//
// The board's log shares the wire, so only lines that START with "JGL:" count.
// The request carries the Wi-Fi password and the API key: never print it, and never add a
// command that reads either back.
#include <ArduinoJson.h>
#include <string.h>
#include <strings.h>   // strcasecmp

#include "timezone.h"

#define JGL_SERIAL_PROTOCOL 2   // 2: JGL:SCAN, and "host" in JGL:SET

struct SetupRequest {
    char ssid[33];   // 802.11 allows 32 bytes; empty = keep the Wi-Fi already saved
    char pass[64];   // WPA2 passphrase: 8-63 characters, or empty for an open network
    char key[65];    // blank = keep the key already on the board
    char zone[48];
    char host[64];   // e.g. api.getjuggling.com; empty = keep the server already on the board
};

enum class SerialCommand { None, Hello, Set, Scan };

// What a whole line from the page asks for. For Set, *payload points at the JSON.
static inline SerialCommand jgl_serial_command(const char* line, const char** payload) {
    static const char HELLO[] = "JGL:HELLO", SCAN[] = "JGL:SCAN", SET[] = "JGL:SET ";
    size_t n = strlen(line);
    if (n && line[n - 1] == '\r') n--;
    if (n == sizeof HELLO - 1 && strncmp(line, HELLO, n) == 0) return SerialCommand::Hello;
    if (n == sizeof SCAN - 1 && strncmp(line, SCAN, n) == 0) return SerialCommand::Scan;
    if (strncmp(line, SET, sizeof SET - 1) == 0) {
        *payload = line + sizeof SET - 1;
        return SerialCommand::Set;
    }
    return SerialCommand::None;
}

// Removes spaces, tabs and line breaks from both ends, in place (a pasted key often has them).
static inline void jgl_trim(char* s) {
    size_t start = 0, n = strlen(s);
    while (start < n && (s[start] == ' ' || s[start] == '\t' || s[start] == '\r' || s[start] == '\n')) start++;
    while (n > start && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) n--;
    memmove(s, s + start, n - start);
    s[n - start] = 0;
}

// The word after "JGL:API " for an HTTP status, or nullptr for "error <code>".
static inline const char* jgl_api_status_word(int code) {
    switch (code) {
        case 200: return "ok";
        case 401: return "refused";     // unknown or revoked key
        case 403: return "forbidden";   // key lacks the time:read scope
        case 429: return "busy";
        default: return nullptr;
    }
}

// Copies one string field; false when it is missing, not a string, or too long.
static inline bool jgl_take(JsonVariantConst v, char* out, size_t size) {
    if (!v.is<const char*>()) return false;
    const char* s = v.as<const char*>();
    if (strlen(s) >= size) return false;
    strcpy(out, s);
    return true;
}

// A bare DNS name: lower-case letters, digits, dots and dashes, at least one dot, and no
// label that is empty or starts or ends with a dash. The board adds https:// itself.
static inline bool jgl_host_ok(const char* h) {
    const size_t n = strlen(h);
    if (n == 0 || !strchr(h, '.')) return false;
    size_t label = 0;
    for (size_t i = 0; i <= n; i++) {
        const char c = h[i];
        if (c == '.' || c == 0) {
            if (label == 0 || label > 63 || h[i - 1] == '-') return false;
            label = 0;
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') {
            if (label == 0 && c == '-') return false;
            label++;
        } else {
            return false;
        }
    }
    return true;
}

// The field the board refuses ("bad_json", "ssid", "pass", "key", "zone", "host"), or nullptr when
// the whole request is good. boardHasKey / boardHasWifi: a blank key or Wi-Fi name may only
// keep one that exists. With a blank name the password is not looked at.
// A saved key only ever goes to the server it was set up for. Moving the display to another
// server needs the key again, so nobody holding the display can send its key elsewhere.
static inline bool jgl_key_survives_host(const char* current, const char* requested) {
    return !requested[0] || strcasecmp(current, requested) == 0;
}

// The server name typed on the phone page: trimmed and lower-cased, then held to the same rules
// as the cable's. False when it isn't a bare host name.
static inline bool jgl_normalise_host(char* h) {
    jgl_trim(h);
    for (char* c = h; *c; c++)
        if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
    return jgl_host_ok(h);
}

static inline const char* jgl_parse_setup(const char* json, bool boardHasKey, bool boardHasWifi, const char* boardHost,
                                          SetupRequest* out) {
    memset(out, 0, sizeof *out);
    JsonDocument doc;
    if (deserializeJson(doc, json) || !doc.is<JsonObjectConst>()) return "bad_json";
    if (!jgl_take(doc["ssid"], out->ssid, sizeof out->ssid)) return "ssid";
    if (!out->ssid[0] && !boardHasWifi) return "ssid";
    if (out->ssid[0]) {
        if (!jgl_take(doc["pass"], out->pass, sizeof out->pass)) return "pass";
        const size_t passLen = strlen(out->pass);
        if (passLen && passLen < 8) return "pass";
    }
    // Trim before the length check could matter: read into a roomier buffer first.
    {
        char raw[sizeof out->key + 32];
        if (!jgl_take(doc["key"], raw, sizeof raw)) return "key";
        jgl_trim(raw);
        if (strlen(raw) >= sizeof out->key) return "key";
        strcpy(out->key, raw);
        memset(raw, 0, sizeof raw);
    }
    if (!out->key[0] && !boardHasKey) return "key";
    if (!jgl_take(doc["zone"], out->zone, sizeof out->zone) || !jgl_zone_rule(out->zone)) return "zone";
    if (!doc["host"].isNull() && (!jgl_take(doc["host"], out->host, sizeof out->host) || !jgl_host_ok(out->host)))
        return "host";
    if (!out->key[0] && !jgl_key_survives_host(boardHost, out->host)) return "host_key";
    return nullptr;
}

// One network the board can see, as a line for the page. JSON, because a network name may
// hold any character, quotes included. False when it doesn't fit in out.
static inline bool jgl_net_line(const char* ssid, int rssi, bool open, char* out, size_t size) {
    JsonDocument doc;
    doc["ssid"] = ssid;
    doc["rssi"] = rssi;
    doc["open"] = open;
    static const char PREFIX[] = "JGL:NET ";
    if (size <= sizeof PREFIX) return false;
    strcpy(out, PREFIX);
    const size_t room = size - (sizeof PREFIX - 1);
    const size_t len = measureJson(doc);
    if (len >= room) return false;
    serializeJson(doc, out + sizeof PREFIX - 1, room);
    return true;
}
