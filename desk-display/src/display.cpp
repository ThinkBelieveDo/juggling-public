// ST7789 240x240 screen + capacitive pad. Runs in its own task: an HTTPS request can
// block the main loop for seconds, and the clock on screen must not stall with it.
#ifdef JGL_DISPLAY_ST7789
#include "display.h"

#include <Arduino.h>
#include <U8g2lib.h>
#include <Arduino_GFX_Library.h>
#include <time.h>

#include "device_config.h"
#include "hms.h"
#include "logo.h"
#include "press.h"

namespace {

// This panel only answers in SPI mode 3; the stock driver uses another mode.
class Panel : public Arduino_ST7789 {
public:
    using Arduino_ST7789::Arduino_ST7789;
    bool begin(int32_t speed) override {
        _override_datamode = SPI_MODE3;
        return Arduino_TFT::begin(speed);
    }
};

constexpr int W = 240, CLOCK_Y = 112, CLOCK_H = 60, FOOT_Y = 186;

// The Juggling mark: spinning beside the foot while a timer runs, large and resting at 5 o'clock when none does.
struct LogoSpot { int x, y, size; };
constexpr LogoSpot LOGO_RUNNING = {8, 176, 60}, LOGO_STOPPED = {70, 80, 100};
constexpr int RUNNING_FOOT_X = LOGO_RUNNING.x + LOGO_RUNNING.size + 2;
constexpr int LOGO_PIXELS = 32 * 32;                    // one frame's face (31 x 31 at size 60)
uint16_t logoPixels[LOGO_PIXELS];

struct Theme { uint16_t bg, fg, accent; };
// Colours for a dark screen.
const Theme RUNNING = {RGB565(0x0b, 0x3d, 0x2e), RGB565(0xff, 0xff, 0xff), RGB565(0x3d, 0xdc, 0x97)};
const Theme STOPPED = {RGB565(0x00, 0x00, 0x00), RGB565(0x9a, 0x9a, 0x9a), RGB565(0x3a, 0x3a, 0x3a)};
const Theme MESSAGE = {RGB565(0x10, 0x1c, 0x3a), RGB565(0xff, 0xff, 0xff), RGB565(0x5c, 0xa8, 0xff)};
const uint16_t WARN = RGB565(0xff, 0xb0, 0x3a);

Arduino_DataBus* bus = nullptr;
Arduino_GFX* gfx = nullptr;
Arduino_Canvas* clockStrip = nullptr;   // off-screen strip: the digits change without flicker

SemaphoreHandle_t lock = nullptr;
ViewState shared;
uint32_t version = 0;
volatile bool setupWanted = false;
Press pressed = Press::None;            // guarded by lock
uint32_t pressedAt = 0;
const char* hint = "";                  // display task only: what letting go would do
uint32_t hintUntil = 0;                 // 0 = while held

const Theme& themeOf(Screen s) {
    return s == Screen::Running ? RUNNING : s == Screen::Stopped ? STOPPED : MESSAGE;
}

int textWidth(Arduino_GFX* g, const char* s) {
    int16_t x, y;
    uint16_t w, h;
    g->getTextBounds(s, 0, 100, &x, &y, &w, &h);
    return w;
}

void centred(Arduino_GFX* g, const char* s, int baseline, uint16_t colour, int left = 0) {
    g->setTextColor(colour);
    g->setCursor(left + (W - left - textWidth(g, s)) / 2, baseline);
    g->print(s);
}

// Drop one whole UTF-8 character from the end (never half of an "ā").
void popChar(String& s) {
    int n = s.length();
    while (n > 0 && (s[n - 1] & 0xC0) == 0x80) n--;
    s.remove(n > 0 ? n - 1 : 0);
}

String fitted(Arduino_GFX* g, String s, int width) {
    if (textWidth(g, s.c_str()) <= width) return s;
    while (s.length() && textWidth(g, (s + "...").c_str()) > width) popChar(s);
    return s + "...";
}

// Word-wrap into at most maxLines centred lines; returns the next baseline.
int wrapped(Arduino_GFX* g, const char* text, int baseline, int step, int maxLines, uint16_t colour) {
    String rest = text;
    rest.trim();
    for (int line = 0; line < maxLines && rest.length(); line++) {
        String take = rest;
        if (line < maxLines - 1) {
            while (textWidth(g, take.c_str()) > W - 16) {
                const int sp = take.lastIndexOf(' ');
                if (sp <= 0) break;
                take = take.substring(0, sp);
            }
        }
        rest = rest.substring(take.length());
        rest.trim();
        centred(g, fitted(g, take, W - 16).c_str(), baseline, colour);
        baseline += step;
    }
    return baseline;
}

void drawClock(const ViewState& v) {
    const Theme& t = themeOf(v.screen);
    char buf[24];
    const time_t now = time(nullptr);
    if (v.startedAt <= 0 || now < 1700000000) strcpy(buf, "-:--:--");
    else jgl_format_hms((int64_t)now - v.startedAt, buf, sizeof buf);
    clockStrip->fillScreen(t.bg);
    clockStrip->setFont(u8g2_font_logisoso42_tn);
    if (textWidth(clockStrip, buf) > W - 8) clockStrip->setFont(u8g2_font_logisoso32_tn);
    centred(clockStrip, buf, 51, t.accent);
    clockStrip->flush();
}

void drawLogo(const LogoSpot& at, uint16_t bg, LogoHands hands) {
    for (int y = 0; y < at.size; y++) {                 // row by row: no big buffer needed
        jgl_logo_render(logoPixels, at.size, 0, y, at.size, 1, JGL_LOGO_ON_DARK, bg, hands);
        gfx->draw16bitRGBBitmap(at.x, at.y + y, logoPixels, at.size, 1);
    }
}

// One animation frame: only the hands' square is sent, in one go, so nothing flickers.
void turnLogo() {
    static const LogoFace f = jgl_logo_face(LOGO_RUNNING.size);
    if (f.side * f.side > LOGO_PIXELS) return;
    jgl_logo_render(logoPixels, LOGO_RUNNING.size, f.x, f.y, f.side, f.side, JGL_LOGO_ON_DARK, RUNNING.bg,
                    jgl_logo_hands(millis(), JGL_LOGO_DAY_MS));
    gfx->draw16bitRGBBitmap(LOGO_RUNNING.x + f.x, LOGO_RUNNING.y + f.y, logoPixels, f.side, f.side);
}

void drawFoot(const ViewState& v) {
    const Theme& t = themeOf(v.screen);
    char foot[64] = "";
    uint16_t footColour = t.fg;
    if (hint[0]) {
        strlcpy(foot, hint, sizeof foot);
        footColour = t.accent == STOPPED.accent ? RUNNING.accent : t.accent;
    } else if (v.problem[0]) {
        strlcpy(foot, v.problem, sizeof foot);
        footColour = WARN;
    } else if (v.screen == Screen::Stopped) {
        strlcpy(foot, "Hold the top to start", sizeof foot);
    } else if (v.screen == Screen::Running && v.startedAt > 0) {
        const time_t s = (time_t)v.startedAt;
        struct tm lt;
        localtime_r(&s, &lt);
        strftime(foot, sizeof foot, "since %H:%M", &lt);
    }
    const int left = v.screen == Screen::Running ? RUNNING_FOOT_X : 0;   // beside the logo
    const int room = W - left - (left ? 6 : 12);
    gfx->fillRect(left, FOOT_Y, W - left, W - FOOT_Y, t.bg);
    gfx->setFont(u8g2_font_helvR14_te);
    if (left && textWidth(gfx, foot) > room) gfx->setFont(u8g2_font_helvR12_te);
    if (foot[0]) centred(gfx, fitted(gfx, foot, room).c_str(), FOOT_Y + 32, footColour, left);
}

void drawFrame(const ViewState& v) {
    const Theme& t = themeOf(v.screen);
    gfx->fillScreen(t.bg);
    gfx->fillRect(0, 0, W, 10, v.problem[0] ? WARN : t.accent);
    gfx->setFont(u8g2_font_helvB18_te);
    int y = wrapped(gfx, v.title, 42, 25, 2, t.fg);
    gfx->setFont(u8g2_font_helvR14_te);
    const int lines = v.screen == Screen::Running ? 1 : 4;
    y = wrapped(gfx, v.line, y + 2, 21, lines, t.fg);
    if (v.line2[0]) wrapped(gfx, v.line2, y + 8, 21, 2, t.accent);

    drawFoot(v);
    if (v.screen == Screen::Running) {
        drawClock(v);
        drawLogo(LOGO_RUNNING, t.bg, jgl_logo_hands(millis(), JGL_LOGO_DAY_MS));
    } else if (v.screen == Screen::Stopped) {
        drawLogo(LOGO_STOPPED, t.bg, JGL_LOGO_REST);
    }
}

// Returns true when the hint under the clock changed.
bool touchTick(const ViewState& v) {
    static Pad pad;
    static Press offered = Press::None;
    const char* before = hint;
    const uint32_t reading = jgl_median3(touchRead(JGL_TOUCH_PIN), touchRead(JGL_TOUCH_PIN), touchRead(JGL_TOUCH_PIN));
    const bool wasDown = pad.downSince != 0;
    const PadEvent e = jgl_pad(pad, reading, millis(), JGL_TOUCH_RATIO);
    if (e.pressed) {
        offered = v.screen == Screen::Running ? Press::Stop : v.screen == Screen::Stopped ? Press::Start : Press::None;
        Serial.printf("[touch] down, reading %u idle %u\n", (unsigned)reading, (unsigned)pad.idle);
    }
    if (e.down) {
        hintUntil = 0;
        switch (jgl_hold(e.heldMs, JGL_SETUP_TOUCH_MS)) {
            case Hold::None: break;
            case Hold::Act:
                hint = offered == Press::Stop ? "Let go to stop" : offered == Press::Start ? "Let go to start" : "";
                break;
            case Hold::Cancel: hint = "Let go to cancel"; break;
            case Hold::Setup: hint = "Let go for setup"; break;
        }
    } else if (e.released) {
        const Hold h = jgl_hold(e.heldMs, JGL_SETUP_TOUCH_MS);
        Serial.printf("[touch] up after %lums, reading %u\n", (unsigned long)e.heldMs, (unsigned)reading);
        hint = "";
        if (h == Hold::None && offered != Press::None) {
            hint = offered == Press::Stop ? "Hold 1 second to stop" : "Hold 1 second to start";
            hintUntil = (millis() + 3000) | 1;
        }
        if (h == Hold::Setup && v.screen != Screen::Setup) setupWanted = true;
        if (h == Hold::Act && offered != Press::None) {
            xSemaphoreTake(lock, portMAX_DELAY);
            pressed = offered;
            pressedAt = millis();
            xSemaphoreGive(lock);
            hint = offered == Press::Stop ? "Stopping..." : "Starting...";
            hintUntil = (millis() + JGL_PRESS_EXPIRES_MS) | 1;
        }
    } else if (wasDown) {
        Serial.printf("[touch] held too long to be a finger; idle is now %u\n", (unsigned)pad.idle);
        hint = "";
    } else if (hintUntil && (int32_t)(millis() - hintUntil) >= 0) {
        hint = "";
        hintUntil = 0;
    }
    return hint != before;
}

void displayTask(void*) {
    uint32_t drawn = 0;
    time_t lastSecond = 0;
    uint32_t lastTurn = 0;
    ViewState v;
    for (;;) {
        xSemaphoreTake(lock, portMAX_DELAY);
        const uint32_t current = version;
        if (current != drawn) v = shared;
        xSemaphoreGive(lock);
        const time_t now = time(nullptr);
        if (current != drawn) {
            if (hintUntil) { hint = ""; hintUntil = 0; }   // the answer arrived
            drawFrame(v);
            drawn = current;
            lastSecond = now;
        } else if (v.screen == Screen::Running && now != lastSecond) {
            drawClock(v);
            lastSecond = now;
        }
        if (v.screen == Screen::Running && millis() - lastTurn >= JGL_LOGO_FRAME_MS) {
            lastTurn = millis();
            turnLogo();
        }
        if (touchTick(v)) drawFoot(v);
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}

}  // namespace

void displayBegin() {
    pinMode(JGL_TFT_POWER_PIN, OUTPUT);
    digitalWrite(JGL_TFT_POWER_PIN, LOW);     // panel supply, on when low
    analogWrite(JGL_TFT_BL_PIN, 255);         // backlight is active low: dark until drawn
    delay(50);
    bus = new Arduino_HWSPI(JGL_TFT_DC_PIN, JGL_TFT_CS_PIN, JGL_TFT_SCLK_PIN, JGL_TFT_MOSI_PIN, GFX_NOT_DEFINED, &SPI);
    gfx = new Panel(bus, GFX_NOT_DEFINED, 0, true, 240, 240, 0, 0, 0, 80);
    clockStrip = new Arduino_Canvas(W, CLOCK_H, gfx, 0, CLOCK_Y);
    if (!gfx->begin(JGL_TFT_HZ) || !clockStrip->begin(GFX_SKIP_OUTPUT_BEGIN)) {
        Serial.println("[display] could not start the screen");
        return;
    }
    gfx->setUTF8Print(true);
    clockStrip->setUTF8Print(true);
    gfx->fillScreen(MESSAGE.bg);
    analogWrite(JGL_TFT_BL_PIN, 255 - JGL_TFT_BRIGHTNESS);
    lock = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(displayTask, "display", 6144, nullptr, 2, nullptr, 1);
    Serial.printf("[display] ready, free heap %u\n", ESP.getFreeHeap());
}

void displayShow(const ViewState& v) {
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (memcmp(&shared, &v, sizeof v) != 0) {   // same picture: don't redraw
        shared = v;
        version++;
    }
    xSemaphoreGive(lock);
}

void displayProblem(const char* problem) {
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (strncmp(shared.problem, problem, sizeof shared.problem - 1) != 0) {
        strlcpy(shared.problem, problem, sizeof shared.problem);
        version++;
    }
    xSemaphoreGive(lock);
}

bool displaySetupRequested() { return setupWanted; }

void displayForgetTouch() { setupWanted = false; }

Press displayTakePress() {
    if (!lock) return Press::None;
    xSemaphoreTake(lock, portMAX_DELAY);
    const Press p = millis() - pressedAt < JGL_PRESS_EXPIRES_MS ? pressed : Press::None;
    pressed = Press::None;
    xSemaphoreGive(lock);
    return p;
}
#endif
