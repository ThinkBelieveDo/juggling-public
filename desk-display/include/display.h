#pragma once
// The screen and touch pad. Boards without a panel (no JGL_DISPLAY_ST7789) get
// no-op versions, so main.cpp never needs to know which board it is on.
#include <stdint.h>

enum class Screen : uint8_t { Message, Setup, Running, Stopped };

struct ViewState {
    Screen screen = Screen::Message;
    char title[96] = "";     // project, or the message heading
    char line[96] = "";      // task / client, or the message detail
    char line2[64] = "";     // Setup only: the page address
    int64_t startedAt = 0;   // Unix seconds; 0 = unknown
    char problem[48] = "";   // non-empty: the last check failed, what is shown may be old
};

enum class Press : uint8_t { None, Start, Stop };

#ifdef JGL_DISPLAY_ST7789
void displayBegin();                       // panel on, starts the drawing task
void displayShow(const ViewState& v);      // replace the whole view
void displayProblem(const char* problem);  // keep the view, flag it as possibly old ("" clears)
bool displaySetupRequested();              // the pad was held for JGL_SETUP_TOUCH_MS
void displayForgetTouch();                 // drop a setup request made while setup was open
Press displayTakePress();                  // a completed press, once; decided by what was on screen at touch-down
#else
static inline void displayBegin() {}
static inline void displayShow(const ViewState&) {}
static inline void displayProblem(const char*) {}
static inline bool displaySetupRequested() { return false; }
static inline void displayForgetTouch() {}
static inline Press displayTakePress() { return Press::None; }
#endif
