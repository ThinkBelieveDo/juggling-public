// Listens instead of polling. Each connection needs a fresh one-time ticket, fetched with
// the API key; the server ends every connection after ~15 minutes so the key is checked
// again. The ticket and the key are never printed.
#include "live.h"

#include <HTTPClient.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <time.h>

#include "device_config.h"
#include "live_policy.h"

extern const char ca_roots_pem[] asm("_binary_certs_ca_roots_pem_start");

namespace {

class Socket : public WebSocketsClient {
public:
    bool tcpOpen() { return clientIsConnected(&_client); }
};

enum class State : uint8_t { Waiting, Connecting, Up };

Socket ws;
String host, key, deviceId;
LiveTimerFn timerFn = nullptr;
State state = State::Waiting;
uint32_t since = 0;          // millis() when this state began
uint32_t waitMs = 0;
uint32_t backoffMs = JGL_LIVE_BACKOFF_MIN_MS;
bool wantsRead = false, dropped = false;

void enter(State s) { state = s; since = millis(); }

void retryLater(uint32_t upMs, uint32_t retryAfterS, const char* why) {
    waitMs = jgl_live_wait_ms(&backoffMs, upMs, retryAfterS, esp_random());
    Serial.printf("[live] %s after %lus; next try in %lus\n", why, (unsigned long)(upMs / 1000),
                  (unsigned long)(waitMs / 1000));
    enter(State::Waiting);
}

void onText(const char* text, size_t len) {
    while (len) {                                         // one frame can carry several lines
        const char* nl = (const char*)memchr(text, '\n', len);
        const size_t n = nl ? (size_t)(nl - text) : len;
        JsonDocument doc;
        if (n && !deserializeJson(doc, text, n) && doc["type"] == "timer_sync") {
            if (doc["running"].is<bool>()) timerFn(doc.as<JsonVariantConst>());
            else wantsRead = true;
        }
        text += nl ? n + 1 : n;
        len -= nl ? n + 1 : n;
    }
}

void onEvent(WStype_t type, uint8_t* payload, size_t len) {
    switch (type) {
        case WStype_CONNECTED:
            Serial.printf("[live] connected, free heap %u\n", ESP.getFreeHeap());
            enter(State::Up);
            wantsRead = true;                             // pushes are changes only: catch up first
            break;
        case WStype_TEXT: onText((const char*)payload, len); break;
        case WStype_DISCONNECTED: dropped = true; break;
        default: break;
    }
}

// Returns false with retryAfterS set when the server asked us to slow down.
bool fetchTicket(String& ticket, uint32_t& retryAfterS) {
    WiFiClientSecure client;
    client.setCACert(ca_roots_pem);
    HTTPClient http;
    http.setTimeout(JGL_HTTP_TIMEOUT_MS);
    http.setReuse(false);
    if (!http.begin(client, "https://" + host + JGL_WS_TICKET_PATH + "?device_id=" + deviceId)) return false;
    static const char* wanted[] = {"Retry-After"};
    http.collectHeaders(wanted, 1);
    http.addHeader("Authorization", "Bearer " + key);
    http.setUserAgent("juggling-desk-display/0.2");
    const int code = http.GET();
    if (code == 200) {
        JsonDocument doc;
        if (!deserializeJson(doc, http.getString())) ticket = doc["ticket"] | "";
    } else {
        Serial.printf("[live] ticket refused: %d\n", code);
        const long ra = http.header("Retry-After").toInt();
        if (ra > 0) retryAfterS = (uint32_t)ra;
    }
    http.end();
    return ticket.length() > 0;
}

void connect() {
    String ticket;
    uint32_t retryAfterS = 0;
    if (!fetchTicket(ticket, retryAfterS)) {
        retryLater(0, retryAfterS, "no ticket");
        return;
    }
    dropped = false;
    enter(State::Connecting);
    ws.beginSslWithCA(host.c_str(), 443, (String(JGL_WS_PATH) + "?ticket=" + ticket).c_str(), ca_roots_pem, "");
    ws.setExtraHeaders("");                               // the library's default claims "Origin: file://"
    ws.setReconnectInterval(0);                           // reconnecting is ours: a ticket works only once
    ws.enableHeartbeat(JGL_WS_PING_MS, JGL_WS_PONG_TIMEOUT_MS, 2);
    ws.loop();                                            // opens the connection (blocks for the handshake)
    if (!ws.tcpOpen()) retryLater(0, 0, "could not connect");
}

}  // namespace

void liveBegin(const String& apiHost, const String& apiKey, LiveTimerFn onTimer) {
    host = apiHost;
    key = apiKey;
    timerFn = onTimer;
    char id[24];
    snprintf(id, sizeof id, "desk-%012llx", (unsigned long long)ESP.getEfuseMac());
    deviceId = id;                                        // lets the server replace our own stale socket
    ws.onEvent(onEvent);
    waitMs = 0;
    enter(State::Waiting);
}

void liveLoop() {
    const bool online = WiFi.status() == WL_CONNECTED && time(nullptr) >= 1700000000;
    if (state == State::Waiting) {
        if (online && millis() - since >= waitMs) connect();
        return;
    }
    const uint32_t lasted = millis() - since;
    const bool wasUp = state == State::Up;
    if (!online) {
        ws.disconnect();
        retryLater(wasUp ? lasted : 0, 0, "Wi-Fi lost");
        return;
    }
    if (!dropped && ws.tcpOpen()) ws.loop();              // never call it closed: it would reuse the ticket
    if (dropped || !ws.tcpOpen()) {
        const bool up = state == State::Up;
        retryLater(up ? millis() - since : 0, 0, "connection closed");
    } else if (state == State::Connecting && millis() - since > JGL_HTTP_TIMEOUT_MS) {
        ws.disconnect();
        retryLater(0, 0, "no answer");
    }
}

bool liveUp() { return state == State::Up; }

bool liveWantsRead() {
    const bool w = wantsRead;
    wantsRead = false;
    return w;
}
