#pragma once
// The API's live connection (WebSocket): the server pushes each timer change.
#include <Arduino.h>
#include <ArduinoJson.h>

typedef void (*LiveTimerFn)(JsonVariantConst timer);

void liveBegin(const String& host, const String& key, LiveTimerFn onTimer);
void liveLoop();        // call often; connects, listens and reconnects
bool liveUp();
bool liveWantsRead();   // true once after connecting, or when a push only says "something changed"
