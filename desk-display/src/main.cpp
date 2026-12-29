// Juggling desk display — ESP32-C3 (LED only) and NM-TV-154 (screen + touch pad).
//
// Wi-Fi -> TLS to the Juggling API with a personal API key -> the running timer,
// kept live over a WebSocket, shown on the screen (or the LED), and started or
// stopped from the touch pad. The serial log also reports the TLS connection's
// memory cost, to judge smaller boards by.
//
// Secrets never live in this repo: the owner types the WiFi password and the API
// key into the guide page, which sends them down the USB cable (serial_setup.h), or
// into the device's own setup page (WiFiManager captive portal). The key is never
// printed — only its first 8 characters.

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include <esp_random.h>
#include <time.h>

#include "device_config.h"
#include "display.h"
#include "iso8601.h"
#include "live.h"
#include "live_policy.h"
#include "serial_setup.h"
#include "setup_ap.h"
#include "recovery.h"
#include "timezone.h"

extern const char ca_roots_pem[] asm("_binary_certs_ca_roots_pem_start");

// ---------------------------------------------------------------- settings
struct Settings {
    String apiHost;
    String apiKey;
    uint32_t pollSeconds;
    String zone;             // "Area/City"; empty until the setup page has saved one
};
static Settings settings;
static Preferences prefs;

static void loadSettings() {
    prefs.begin("jgl", false);   // read-write: creates the namespace on a fresh board instead of logging an error
    // isKey first: on a fresh board each missing setting would otherwise log an error.
    auto text = [](const char* k, const char* fallback) { return prefs.isKey(k) ? prefs.getString(k) : String(fallback); };
    settings.apiHost = text("host", JGL_DEFAULT_API_HOST);
    settings.apiKey = text("key", "");
    settings.pollSeconds = prefs.isKey("poll") ? prefs.getUInt("poll") : JGL_DEFAULT_POLL_SECONDS;
    settings.zone = text("zone", "");
    prefs.end();
    if (settings.pollSeconds < 5) settings.pollSeconds = 5;
}

static void saveSettings() {
    prefs.begin("jgl", false);
    prefs.putString("host", settings.apiHost);
    prefs.putString("key", settings.apiKey);
    prefs.putUInt("poll", settings.pollSeconds);
    prefs.putString("zone", settings.zone);
    prefs.end();
}

static const char* zoneName() { return settings.zone.length() ? settings.zone.c_str() : JGL_DEFAULT_ZONE; }

static String keyPrefix() {
    if (settings.apiKey.length() < 8) return settings.apiKey.length() ? "(short key)" : "(none)";
    return settings.apiKey.substring(0, 8) + "...";
}

// ---------------------------------------------------------------- LED
enum class LedMode { Off, On, Blink };
static LedMode ledMode = LedMode::Blink;

static void ledWrite(bool lit) {
#ifndef JGL_LED_PIN
    (void)lit;                                // this board has no LED
#elif JGL_LED_ACTIVE_LOW
    digitalWrite(JGL_LED_PIN, lit ? LOW : HIGH);
#else
    digitalWrite(JGL_LED_PIN, lit ? HIGH : LOW);
#endif
}

static void ledTick() {
    switch (ledMode) {
        case LedMode::Off: ledWrite(false); break;
        case LedMode::On: ledWrite(true); break;
        case LedMode::Blink: ledWrite((millis() / 200) % 2); break;
    }
}

// Last successful poll. A single failed poll on a marginal Wi-Fi link must not
// throw away what we already know about the timer.
static uint32_t lastGoodMs = 0;          // millis() of the last HTTP 200, 0 = never
static bool lastGoodRunning = false;     // what that poll said
static uint8_t failuresInARow = 0;
static uint32_t lastHeardMs = 0;   // when Juggling last answered anything (see recovery.h)

// Decide what the LED shows after a poll FAILS (Wi-Fi down, TLS timeout, HTTP error).
//   msSinceGood     ms since the last good poll (meaningless when lastGoodMs == 0)
//   failures        consecutive failed polls, including this one
//   lastRunning     what the last good poll said
// Blink means "I don't know"; On/Off means "I'm confident the timer is running/stopped".
static LedMode ledAfterFailure(uint32_t msSinceGood, uint8_t failures, bool lastRunning) {
    // Open question: what a failed check should show. For now, the earlier behaviour.
    (void)msSinceGood; (void)failures; (void)lastRunning;
    return LedMode::Blink;
}

static void pollFailed() {
    if (failuresInARow < 255) failuresInARow++;
    ledMode = lastGoodMs == 0 ? LedMode::Blink
                              : ledAfterFailure(millis() - lastGoodMs, failuresInARow, lastGoodRunning);
}

static void pollSucceeded(bool running) {
    lastGoodMs = millis();
    if (lastGoodMs == 0) lastGoodMs = 1;
    lastGoodRunning = running;
    failuresInARow = 0;
    ledMode = running ? LedMode::On : LedMode::Off;
}

// ---------------------------------------------------------------- screen
static void showMessage(const char* title, const char* line, const char* line2 = "",
                        Screen screen = Screen::Message) {
    ViewState v;
    memset(&v, 0, sizeof v);                  // displayShow compares raw bytes
    v.screen = screen;
    strlcpy(v.title, title, sizeof v.title);
    strlcpy(v.line, line, sizeof v.line);
    strlcpy(v.line2, line2, sizeof v.line2);
    displayShow(v);
}

static void showTimer(const char* project, const char* detail, int64_t started) {
    ViewState v;
    memset(&v, 0, sizeof v);
    v.screen = Screen::Running;
    strlcpy(v.title, project, sizeof v.title);
    strlcpy(v.line, detail, sizeof v.line);
    v.startedAt = started;
    displayShow(v);
}

// A failed check keeps the last known timer on screen and says so underneath.
// Before the first good check there is nothing to keep, so explain instead.
static void showFailure(const char* problem, const char* detail) {
    if (lastGoodMs == 0) showMessage(problem, detail);
    else displayProblem(problem);
}

// ---------------------------------------------------------------- setup over USB
// The guide page sends Wi-Fi, key and time zone as one line (see serial_setup.h). Called
// from every wait the board can sit in, including the setup portal, so a fresh board answers.
static char rxLine[512];
static size_t rxLen = 0;
static bool rxTooLong = false;
static char lastWifiReason[40] = "";

// Whether the Wi-Fi driver holds a network to keep (false if the driver isn't started).
static bool wifiSaved() {
    wifi_config_t conf;
    return esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0] != 0;
}

static void applySetup(const SetupRequest& r) {
    if (r.key[0]) settings.apiKey = r.key;
    if (r.host[0]) settings.apiHost = r.host;
    settings.zone = r.zone;
    saveSettings();
    if (r.ssid[0]) {
        // Store the network where boot reads it back (the driver's saved station config).
        esp_wifi_set_storage(WIFI_STORAGE_FLASH);
        WiFi.persistent(true);
        WiFi.mode(WIFI_STA);
        WiFi.begin(r.ssid, r.pass);
    }
    Serial.printf("[setup] saved over USB: wifi=\"%s\" host=%s key=%s zone=%s\n", r.ssid[0] ? r.ssid : "(kept)", settings.apiHost.c_str(),
                  keyPrefix().c_str(), zoneName());
}

// The page's network list. A scan already running (the setup page starts one) is waited for.
static void listNetworks() {
    if (!(WiFi.getMode() & WIFI_STA)) WiFi.mode(WiFi.getMode() == WIFI_AP ? WIFI_AP_STA : WIFI_STA);
    auto scan = []() {
        int n = WiFi.scanNetworks();
        for (uint32_t start = millis(); n == WIFI_SCAN_RUNNING && millis() - start < 10000;) {
            delay(100);
            n = WiFi.scanComplete();
        }
        return n;
    };
    int n = scan();
    // While it is starting to join, the chip refuses a scan or reports none at once. Stop the
    // attempt (the join loop retries), give the driver a moment, and look again.
    for (int tries = 0; n <= 0 && tries < 3 && WiFi.status() != WL_CONNECTED; tries++) {
        WiFi.disconnect(false);
        delay(500);
        n = scan();
    }
    Serial.printf("[wifi] scan for the page: %d networks (status %d)\n", n, (int)WiFi.status());
    char line[160];
    int sent = 0;
    for (int i = 0; i < n && sent < 30; i++) {
        if (jgl_net_line(WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN, line, sizeof line)) {
            Serial.println(line);
            sent++;
        }
    }
    Serial.printf("JGL:NETS %d\n", sent);
}

static void handleSerialLine(const char* line) {
    const char* payload = nullptr;
    switch (jgl_serial_command(line, &payload)) {
        case SerialCommand::None: return;
        case SerialCommand::Hello: Serial.printf("JGL:READY %d\n", JGL_SERIAL_PROTOCOL); return;
        case SerialCommand::Scan: listNetworks(); return;
        case SerialCommand::Set: {
            static SetupRequest req;
            const char* refused = jgl_parse_setup(payload, !settings.apiKey.isEmpty(), wifiSaved(), settings.apiHost.c_str(), &req);
            if (refused) {
                Serial.printf("JGL:ERR %s\n", refused);
            } else {
                applySetup(req);
                Serial.println("JGL:OK");
                showMessage("Settings saved", "Restarting");
            }
            memset(&req, 0, sizeof req);
            if (refused) return;
            Serial.flush();
            delay(500);
            ESP.restart();
        }
    }
}

static void serviceSerial() {
    while (Serial.available()) {
        const int c = Serial.read();
        if (c == '\n') {
            rxLine[rxLen] = 0;
            if (!rxTooLong) handleSerialLine(rxLine);
            memset(rxLine, 0, rxLen);   // the line may hold the Wi-Fi password
            rxLen = 0;
            rxTooLong = false;
        } else if (rxLen < sizeof rxLine - 1) {
            rxLine[rxLen++] = (char)c;
        } else {
            rxTooLong = true;
        }
    }
}

// ---------------------------------------------------------------- setup portal
// Boards whose BOOT button is sealed inside the case ask for setup by holding the
// touch pad instead: remember the request and restart into the setup page.
static void restartIntoSetupIfAsked() {
    if (!displaySetupRequested()) return;
    Serial.println("[setup] pad held: restarting into the setup page");
    prefs.begin("jgl", false);
    prefs.putBool("setup", true);
    prefs.end();
    showMessage("Opening setup", "Let go of the pad");
    delay(1500);
    ESP.restart();
}

static bool takeSetupRequest() {
    prefs.begin("jgl", false);
    const bool asked = prefs.getBool("setup", false);
    if (asked) prefs.remove("setup");
    prefs.end();
    return asked;
}

static bool setupButtonHeld() {
#ifdef JGL_SETUP_BUTTON_PIN
    pinMode(JGL_SETUP_BUTTON_PIN, INPUT_PULLUP);
    uint32_t start = millis();
    while (digitalRead(JGL_SETUP_BUTTON_PIN) == LOW) {
        ledWrite((millis() / 100) % 2);
        if (millis() - start >= JGL_SETUP_HOLD_MS) return true;
        delay(10);
    }
#endif
    return false;
}

// Some boards (the C3 SuperMini) need a lower TX power to be heard at all.
// Re-applied on every Wi-Fi start because a mode change resets it.
static void applyTxPower() {
#ifdef JGL_WIFI_TX_POWER
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { WiFi.setTxPower(JGL_WIFI_TX_POWER); },
                 ARDUINO_EVENT_WIFI_AP_START);
#endif
}

// Log why the station drops — the only way to tell a wrong password from no signal.
static void logWifiEvents() {
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
        const char* name = WiFi.disconnectReasonName((wifi_err_reason_t)info.wifi_sta_disconnected.reason);
        Serial.printf("[wifi] disconnected, reason %u (%s)\n", info.wifi_sta_disconnected.reason, name);
        // The driver logs its own "leaving" after each failed try; keep the reason that explains it.
        const uint8_t r = info.wifi_sta_disconnected.reason;
        if (r != WIFI_REASON_ASSOC_LEAVE && r != WIFI_REASON_STA_LEAVING) strlcpy(lastWifiReason, name, sizeof lastWifiReason);
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) {
        Serial.printf("[wifi] station started, tx power %d (quarter-dBm)\n", (int)WiFi.getTxPower());
    }, ARDUINO_EVENT_WIFI_STA_START);
}

static const char* authName(wifi_auth_mode_t m) {
    switch (m) {
        case WIFI_AUTH_OPEN: return "open";
        case WIFI_AUTH_WPA2_PSK: return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
        case WIFI_AUTH_WPA3_PSK: return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3 transition";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
        default: return "other";
    }
}

// One scan at boot, so a join failure can be read against what the router really is.
static void logNetwork(const String& ssid) {
    const int n = WiFi.scanNetworks(false, false);
    bool found = false;
    for (int i = 0; i < n; i++) {
        if (WiFi.SSID(i) != ssid) continue;
        found = true;
        Serial.printf("[wifi] saw \"%s\": channel %ld, rssi %ld dBm, security %s, bssid %s\n", ssid.c_str(),
                      (long)WiFi.channel(i), (long)WiFi.RSSI(i), authName(WiFi.encryptionType(i)),
                      WiFi.BSSIDstr(i).c_str());
    }
    if (!found) Serial.printf("[wifi] \"%s\" not seen in a scan of %d networks\n", ssid.c_str(), n);
    WiFi.scanDelete();
}

// Join the saved network and KEEP trying with backoff. A desk device must never
// strand itself in setup mode because the router rebooted; setup opens only on
// the held button or when nothing is saved.
static void connectSaved(const String& ssid, const String& pass) {
    uint32_t backoffMs = 15000;
    showMessage("Joining Wi-Fi", ssid.c_str());
    for (uint32_t attempt = 1;; attempt++) {
        WiFi.disconnect(true, false);
        delay(200);
        WiFi.mode(WIFI_STA);
        WiFi.setSleep(false);   // modem power-save is a known cause of C3 handshake timeouts
        WiFi.begin(ssid.c_str(), pass.c_str());
#ifdef JGL_STA_TX_POWER
        WiFi.setTxPower(JGL_STA_TX_POWER);   // must follow begin(): begin() resets it
#endif
        Serial.printf("[wifi] joining \"%s\" (attempt %lu, tx power %d qdBm, sleep off)\n", ssid.c_str(),
                      (unsigned long)attempt, (int)WiFi.getTxPower());
        const uint32_t start = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
            ledWrite((millis() / 200) % 2);
            restartIntoSetupIfAsked();
            serviceSerial();
            delay(50);
        }
        if (WiFi.status() == WL_CONNECTED) {
            Serial.println("JGL:WIFI joined");
            return;
        }
        Serial.printf("JGL:WIFI failed %s\n", lastWifiReason[0] ? lastWifiReason : "TIMEOUT");
        Serial.printf("[wifi] not joined; retrying in %lus\n", (unsigned long)(backoffMs / 1000));
        showMessage("Can't join Wi-Fi", ssid.c_str(), "Still trying. Hold the top to change it.");
        for (uint32_t w = millis(); millis() - w < backoffMs;) {
            ledWrite((millis() / 200) % 2);
            restartIntoSetupIfAsked();
            serviceSerial();
            delay(50);
        }
        if (backoffMs < 60000) backoffMs *= 2;
        if (backoffMs > 60000) backoffMs = 60000;
    }
}

// Turns the time zone box into a list, and on a device that has never saved one picks the
// phone's own zone. Without scripts the box stays a box you can type in.
static const char ZONE_SCRIPT[] = R"(<script>addEventListener('DOMContentLoaded',function(){try{
var i=document.getElementById('zone'),p=Intl.DateTimeFormat().resolvedOptions().timeZone;
if(!i)return;if(i.dataset.fresh&&p)i.value=p;
var a=Intl.supportedValuesOf?Intl.supportedValuesOf('timeZone'):[];if(!a.length)return;
if(a.indexOf(i.value)<0)a.push(i.value);a.sort();
var s=document.createElement('select');s.name=i.name;s.id=i.id;
a.forEach(function(z){s.add(new Option(z.replace(/_/g,' '),z,false,z==i.value))});
i.replaceWith(s)}catch(e){}})</script>)";

static void runWifiAndSetup(bool forcePortal) {
    logWifiEvents();
    applyTxPower();
    // Several access points can share one name, and by default the first one heard wins,
    // however weak it is. Look at them all and take the strongest.
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    WiFiManager wm;
    wm.setDebugOutput(false);   // its verbose levels echo the WiFi password
    wm.setConnectTimeout(20);
    wm.setConfigPortalTimeout(0);

    char pollBuf[8];
    snprintf(pollBuf, sizeof pollBuf, "%lu", (unsigned long)settings.pollSeconds);
    WiFiManagerParameter pHost("host", "Juggling API host", settings.apiHost.c_str(), 64);
    // The key field is never prefilled: the page must not echo a stored key.
    WiFiManagerParameter pKey("key", "API key (leave blank to keep the current one)", "", 64,
                              "type='password' autocomplete='off'");
    WiFiManagerParameter pPoll("poll", "Check every (seconds)", pollBuf, 6);
    wm.addParameter(&pHost);
    wm.addParameter(&pKey);
    wm.addParameter(&pPoll);
    WiFiManagerParameter pZone("zone", "Time zone", zoneName(), 40, settings.zone.length() ? "" : "data-fresh='1'");
    wm.addParameter(&pZone);
    wm.setCustomHeadElement(ZONE_SCRIPT);

    bool paramsSaved = false;
    wm.setSaveParamsCallback([&]() { paramsSaved = true; });
    wm.setSaveConfigCallback([&]() { paramsSaved = true; });

    char apName[32];
    uint64_t mac = ESP.getEfuseMac();
    snprintf(apName, sizeof apName, "%s%04X", JGL_SETUP_AP_PREFIX, (unsigned)((mac >> 32) & 0xFFFF));

    // A fresh password each time setup opens, shown on the screen (never one written in the source).
    char apPass[JGL_AP_PASSWORD_LEN + 1];
    jgl_make_ap_password(esp_random, apPass, sizeof apPass);
    char joinText[96];
    snprintf(joinText, sizeof joinText, "Join Wi-Fi %s password %s", apName, apPass);
    // The phone page and the USB cable both stay open until one of them saves. Non-blocking,
    // so this loop must do what WiFiManager's blocking loop did for us: stop when the portal
    // closes (its Exit button), and after a phone save that didn't join, turn the station off
    // again — left on, it keeps hunting for that network and the setup Wi-Fi drops the phone.
    bool phoneSaved = false;
    wm.setPreSaveConfigCallback([&]() { phoneSaved = true; });
    auto runPortal = [&]() {
        wm.setConfigPortalBlocking(false);
        wm.startConfigPortal(apName, apPass);
        while (wm.getConfigPortalActive()) {
            if (wm.process()) break;          // joined the network typed on the phone
            if (phoneSaved && WiFi.status() != WL_CONNECTED) {
                phoneSaved = false;
                WiFi.disconnect(false);
                WiFi.enableSTA(false);
                Serial.println("[setup] couldn't join that network; the setup page stays open");
            }
            serviceSerial();
            delay(10);
        }
    };
    const bool needPortal = forcePortal || settings.apiKey.isEmpty();
    if (needPortal) {
        Serial.printf("[setup] Join Wi-Fi \"%s\" (password \"%s\") and open http://192.168.4.1\n",
                      apName, apPass);
        ledMode = LedMode::Blink;
        showMessage("Set me up", joinText, "then open 192.168.4.1", Screen::Setup);
        wm.setAPCallback([](WiFiManager*) {
            Serial.printf("[setup] access point up, tx power %d (quarter-dBm)\n", (int)WiFi.getTxPower());
        });
        runPortal();
    } else {
        // The saved credentials live in the Wi-Fi driver, which must be started before
        // they can be read — otherwise the SSID comes back empty.
        WiFi.mode(WIFI_STA);
        const String ssid = wm.getWiFiSSID(true);
        if (ssid.isEmpty()) {
            Serial.printf("[wifi] no saved network; opening setup page \"%s\"\n", apName);
            showMessage("Set me up", joinText, "then open 192.168.4.1", Screen::Setup);
            runPortal();
        } else {
            logNetwork(ssid);
            connectSaved(ssid, wm.getWiFiPass(true));
        }
    }

    if (paramsSaved) {
        char host[65];
        strlcpy(host, pHost.getValue(), sizeof host);
        String key = pKey.getValue();
        key.trim();
        if (!jgl_normalise_host(host)) {
            if (host[0]) Serial.printf("[setup] \"%s\" isn't a server name; keeping %s\n", host, settings.apiHost.c_str());
        } else {
            if (key.isEmpty() && !jgl_key_survives_host(settings.apiHost.c_str(), host)) {
                // Never send the saved key to a server it wasn't set up for: ask for it again.
                Serial.println("[setup] new server and no key given: the key must be entered again");
                settings.apiKey = "";
            }
            settings.apiHost = host;
        }
        if (key.length()) settings.apiKey = key;
        long poll = atol(pPoll.getValue());
        if (poll >= 5 && poll <= 3600) settings.pollSeconds = (uint32_t)poll;
        String zone = pZone.getValue();
        zone.trim();
        if (jgl_zone_rule(zone.c_str())) settings.zone = zone;
        else Serial.printf("[setup] time zone \"%s\" not known; keeping %s\n", zone.c_str(), zoneName());
        saveSettings();
        Serial.printf("[setup] saved: host=%s key=%s poll=%lus zone=%s\n", settings.apiHost.c_str(),
                      keyPrefix().c_str(), (unsigned long)settings.pollSeconds, zoneName());
        if (settings.apiKey.isEmpty()) {   // no key (the server changed): start again in setup
            showMessage("Key needed", "Restarting into setup");
            delay(1500);
            ESP.restart();
        }
    }
}

// ---------------------------------------------------------------- time
static bool waitForTime(uint32_t timeoutMs) {
    const char* rule = jgl_zone_rule(zoneName());
    configTzTime(rule ? rule : "UTC0", JGL_NTP_SERVER_1, JGL_NTP_SERVER_2);
    uint32_t start = millis();
    while (time(nullptr) < 1700000000 && millis() - start < timeoutMs) {
        serviceSerial();
        delay(100);
    }
    return time(nullptr) >= 1700000000;
}

static String formatElapsed(int64_t seconds) {
    if (seconds < 0) seconds = 0;
    int64_t mins = seconds / 60;
    char buf[24];
    if (mins >= 60) snprintf(buf, sizeof buf, "%lldh %02lldm", mins / 60, mins % 60);
    else snprintf(buf, sizeof buf, "%lldm", mins);
    return buf;
}

static String localHHMM(int64_t epoch) {
    time_t t = (time_t)epoch;
    struct tm lt;
    localtime_r(&t, &lt);
    char buf[8];
    strftime(buf, sizeof buf, "%H:%M", &lt);
    return buf;
}

// ---------------------------------------------------------------- timer state
// Same shape from a read and from a push. Pushes are state, not events: each change can
// arrive twice, and showing the same timer again changes nothing.
static void applyTimer(JsonVariantConst timer, const char* source) {
    if (!(timer["running"] | false)) {
        Serial.printf("[timer] not running (%s)\n", source);
        showMessage("Not running", "Juggling", "", Screen::Stopped);
        pollSucceeded(false);
        return;
    }
    const char* project = timer["project_name"] | "Unassigned";
    const char* task = timer["task_name"] | (timer["client_name"] | "");
    const char* startedAt = timer["started_at"] | "";
    int64_t started = 0;
    if (jgl_parse_iso8601(startedAt, &started)) {
        Serial.printf("[timer] RUNNING (%s)  %s / %s  since %s (%s)\n", source, project, task,
                      localHHMM(started).c_str(), formatElapsed((int64_t)time(nullptr) - started).c_str());
    } else {
        Serial.printf("[timer] RUNNING (%s)  %s / %s  (unreadable start time \"%s\")\n", source, project, task,
                      startedAt);
    }
    showTimer(project, task, started);
    pollSucceeded(true);
}

static void onPush(JsonVariantConst timer) { applyTimer(timer, "push"); }

// ---------------------------------------------------------------- poll
// The driver can go on reporting "connected" after the link has stopped carrying
// traffic, and then nothing recovers until the board is unplugged. So judge the link by
// whether requests get through, and restart the radio when several in a row do not.
static void rejoinIfStuck() {
    static uint8_t unreachable = 0;
    if (!jgl_rejoin_due(&unreachable, lastGoodMs != 0 && failuresInARow <= 1)) return;   // <= 1: a check worked since
    Serial.printf("[wifi] %d checks in a row got nowhere; rejoining (rssi %d dBm)\n",
                  JGL_REJOIN_AFTER_FAILURES, (int)WiFi.RSSI());
    WiFi.disconnect(true, false);             // radio off, saved network kept
    delay(200);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin();
#ifdef JGL_STA_TX_POWER
    WiFi.setTxPower(JGL_STA_TX_POWER);
#endif
}

static void pollOnce() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("[poll] Wi-Fi not connected; waiting for reconnect");
        showFailure("Wi-Fi lost", "Waiting to reconnect");
        pollFailed();
        rejoinIfStuck();
        return;
    }

    if (time(nullptr) < 1700000000) {
        Serial.println("[poll] clock not set yet (NTP pending); skipping HTTPS — certificates can't be checked");
        showFailure("Setting the clock", "Waiting for the time");
        pollFailed();
        rejoinIfStuck();   // the time comes from the internet: a link that carries nothing never sets it
        return;
    }

    const uint32_t heapBefore = ESP.getFreeHeap();
    uint32_t heapConnected = 0;

    WiFiClientSecure client;
    client.setCACert(ca_roots_pem);
    HTTPClient http;
    http.setTimeout(JGL_HTTP_TIMEOUT_MS);
    http.setReuse(false);
    String url = "https://" + settings.apiHost + JGL_CURRENT_ACTIVE_PATH;
    if (!http.begin(client, url)) {
        Serial.println("[poll] could not start request");
        showFailure("Can't reach Juggling", settings.apiHost.c_str());
        pollFailed();
        return;
    }
    http.addHeader("Authorization", "Bearer " + settings.apiKey);
    http.addHeader("Accept", "application/json");
    http.setUserAgent("juggling-desk-display/0.2");

    const uint32_t t0 = millis();
    const int code = http.GET();
    String body = code > 0 ? http.getString() : String();
    heapConnected = ESP.getFreeHeap();   // TLS session still allocated here
    http.end();
    if (code > 0) lastHeardMs = millis();
    const uint32_t took = millis() - t0;

    Serial.printf("[heap] before=%u connected=%u tls_cost=%d min_ever=%u largest_block=%u (took %ums)\n",
                  heapBefore, heapConnected, (int)heapBefore - (int)heapConnected, ESP.getMinFreeHeap(),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), took);

    if (code <= 0) {
        char tlsErr[128] = "";
        int tlsCode = client.lastError(tlsErr, sizeof tlsErr);
        IPAddress ip;
        bool dns = WiFi.hostByName(settings.apiHost.c_str(), ip);
        Serial.printf("[poll] connection failed: %s | tls %d: %s | dns %s -> %s | clock %s\n",
                      HTTPClient::errorToString(code).c_str(), tlsCode, tlsErr, settings.apiHost.c_str(),
                      dns ? ip.toString().c_str() : "FAILED", localHHMM(time(nullptr)).c_str());
        Serial.println("JGL:API error unreachable");
        showFailure("Can't reach Juggling", settings.apiHost.c_str());
        pollFailed();
        rejoinIfStuck();
        return;
    }

    if (const char* word = jgl_api_status_word(code)) Serial.printf("JGL:API %s\n", word);
    else Serial.printf("JGL:API error %d\n", code);

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, body);
    if (code != 200) {
        const char* apiCode = err ? "" : (doc["code"] | "");
        Serial.printf("[poll] HTTP %d %s\n", code, apiCode);
        char detail[48];
        snprintf(detail, sizeof detail, "Juggling answered with error %d", code);
        if (code == 401) showFailure("API key refused", "Hold the top to enter a new key");
        else showFailure("Juggling error", detail);
        pollFailed();
        return;
    }
    if (err) {
        Serial.printf("[poll] HTTP 200 but unreadable JSON: %s\n", err.c_str());
        showFailure("Juggling error", "Unreadable answer");
        pollFailed();
        return;
    }

    applyTimer(doc.as<JsonVariantConst>(), "read");
}

// ---------------------------------------------------------------- button
// One request per press, never retried: a start whose answer got lost may well have
// worked, and repeating it blindly is how a second timer appears. Ask instead.
static void act(Press press) {
    const bool stop = press == Press::Stop;
    const char* failed = stop ? "Didn't stop, try again" : "Didn't start, try again";
    Serial.printf("[button] %s\n", stop ? "stop" : "start");
    if (WiFi.status() != WL_CONNECTED) {
        displayProblem(failed);
        return;
    }
    WiFiClientSecure client;
    client.setCACert(ca_roots_pem);
    HTTPClient http;
    http.setTimeout(JGL_HTTP_TIMEOUT_MS);
    http.setReuse(false);
    int code = -1;
    JsonDocument doc;
    if (http.begin(client, "https://" + settings.apiHost + (stop ? JGL_STOP_PATH : JGL_START_PATH))) {
        http.addHeader("Authorization", "Bearer " + settings.apiKey);
        http.addHeader("Accept", "application/json");
        http.addHeader("Content-Type", "application/json");
        http.setUserAgent("juggling-desk-display/0.3");
        code = http.sendRequest(stop ? "PUT" : "POST", String("{}"));
        if (code > 0 && deserializeJson(doc, http.getString())) doc.clear();
        http.end();
    }
    if (code > 0) lastHeardMs = millis();
    Serial.printf("[button] HTTP %d %s\n", code, doc["code"] | "");
    if (code >= 200 && code < 300 && doc["running"].is<bool>()) {
        applyTimer(doc.as<JsonVariantConst>(), "button");
        return;
    }
    pollOnce();                                // show the truth, whatever went wrong
    if (code == 403) displayProblem("This key is read-only");
    else if (code == 429) displayProblem("Too fast, wait a moment");
    else if (lastGoodRunning == stop) displayProblem(failed);
}

// ---------------------------------------------------------------- main
static uint32_t lastPoll = 0;

void setup() {
    Serial.setRxBufferSize(1024);             // a setup line can pass the default 256 bytes
    Serial.begin(115200);
    for (uint32_t s = millis(); !Serial && millis() - s < 2000;) delay(10);
#ifdef JGL_LED_PIN
    pinMode(JGL_LED_PIN, OUTPUT);
#endif
    ledWrite(false);

    Serial.printf("\n[boot] Juggling desk display, chip %s rev %d, free heap %u\n", ESP.getChipModel(),
                  ESP.getChipRevision(), ESP.getFreeHeap());
    Serial.printf("JGL:READY %d\n", JGL_SERIAL_PROTOCOL);
    displayBegin();
    loadSettings();
    const bool force = setupButtonHeld() || takeSetupRequest();
    if (force) Serial.println("[boot] setup asked for: opening the setup page");
    runWifiAndSetup(force);
    displayForgetTouch();

    Serial.printf("[wifi] connected: %s  rssi %d dBm, power saving %s\n", WiFi.localIP().toString().c_str(),
                  WiFi.RSSI(), WiFi.getSleep() == WIFI_PS_NONE ? "off" : "ON");
    Serial.printf("[cfg] host=%s key=%s poll=%lus zone=%s\n", settings.apiHost.c_str(), keyPrefix().c_str(),
                  (unsigned long)settings.pollSeconds, zoneName());
    if (!waitForTime(15000)) Serial.println("[time] NTP not answering yet; TLS will fail until the clock is set");
    else Serial.printf("[time] clock set: %s local\n", localHHMM(time(nullptr)).c_str());

    liveBegin(settings.apiHost, settings.apiKey, onPush);
    lastHeardMs = millis();                   // the 15 minutes count from here
    pollOnce();
    lastPoll = millis();
}

// The last resort, when restarting the Wi-Fi hasn't brought Juggling back. Settings are
// saved, so a restart loses nothing; while the internet stays down it repeats every 15 minutes.
static void restartIfLongSilent() {
    if (liveUp()) lastHeardMs = millis();
    if (!jgl_restart_due(millis(), lastHeardMs)) return;
    Serial.printf("[wifi] no answer from Juggling for %u min; restarting the board\n", JGL_RESTART_AFTER_MS / 60000u);
    showMessage("Restarting", "No answer from Juggling", "for 15 minutes");
    delay(2000);
    ESP.restart();
}

void loop() {
    ledTick();
    serviceSerial();
    restartIntoSetupIfAsked();
    const Press press = displayTakePress();
    if (press != Press::None) act(press);
    const bool wasLive = liveUp();
    liveLoop();
    if (wasLive && !liveUp()) lastPoll = millis();   // just dropped: give the reconnect a moment first
    const uint32_t every = jgl_poll_interval_s(liveUp(), settings.pollSeconds, JGL_SAFETY_POLL_SECONDS);
    if (liveWantsRead() || millis() - lastPoll >= every * 1000UL) {
        pollOnce();
        lastPoll = millis();
    }
    restartIfLongSilent();
    delay(20);
}
