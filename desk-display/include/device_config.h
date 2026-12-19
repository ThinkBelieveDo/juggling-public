#pragma once
// Defaults only. Everything here can be changed on the device's setup page
// (stored in NVS), so a new value never needs a rebuild. No secrets here:
// the WiFi password and the API key are typed into the setup page by the owner.

#define JGL_DEFAULT_API_HOST      "api.getjuggling.com"
#define JGL_CURRENT_ACTIVE_PATH   "/api/v1/time-tracks/current-active"
#define JGL_DEFAULT_POLL_SECONDS  15
#define JGL_DEFAULT_ZONE          "Pacific/Auckland"   // until the setup page has saved one; it offers the phone's own zone
#define JGL_NTP_SERVER_1          "pool.ntp.org"
#define JGL_NTP_SERVER_2          "time.google.com"
#define JGL_SETUP_AP_PREFIX       "Juggling-Desk-"
#define JGL_SETUP_HOLD_MS         3000               // hold the BOOT button this long at power-on to re-run setup
#define JGL_HTTP_TIMEOUT_MS       10000
#define JGL_REJOIN_AFTER_FAILURES 3
#define JGL_SETUP_TOUCH_MS         5000               // boards with a touch pad: hold it this long, any time, for setup
#define JGL_PRESS_EXPIRES_MS       15000              // a press we could not act on by then is dropped, never acted on late
#define JGL_TOUCH_RATIO           85                 // touched when the reading falls below this % of its idle level
#define JGL_TFT_BRIGHTNESS        200                // 0-255
#define JGL_TFT_HZ                40000000
#define JGL_LOGO_DAY_MS           9000               // running: the logo's clock goes from 6am to 5pm in this time, as in the animated Juggling logo
#define JGL_LOGO_FRAME_MS         25                 // time between animation frames

// Live connection. While it is up the timer is pushed to us and plain reads drop to the
// safety interval; while it is down we fall back to the owner's "check every" setting.
#define JGL_WS_TICKET_PATH        "/api/v1/auth/ws-ticket"
#define JGL_WS_PATH               "/api/v1/ws/connect"
#define JGL_SAFETY_POLL_SECONDS   300
#define JGL_WS_PING_MS            45000              // our own ping finds a dead link; the server's is every 54 s
#define JGL_WS_PONG_TIMEOUT_MS    10000

// The pad's two actions. Needs a key with time:write. A started entry has no project:
// the API never lets a key choose what gets billed.
#define JGL_START_PATH            "/api/v1/time-tracks"
#define JGL_STOP_PATH             "/api/v1/time-tracks/current/stop"
