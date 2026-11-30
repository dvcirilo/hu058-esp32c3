// Buttons, the settings menu and the normal display cycle.
#pragma once
#include <Arduino.h>
#include <RtcDS1302.h>  // RtcDateTime (its own header is not self-contained)

void uiBegin();
void uiLoop(const RtcDateTime &now, bool timeValid, bool newSecond);  // call every ~10ms
void uiSetAutoBrightness(uint8_t step);
void uiSetClimate(int16_t tempX10, int16_t rhX10);
void uiClearClimate();  // no recent reading: hide temperature and humidity
void uiClearRecords();
void uiShowMessage(const char *s);  // 4 characters, shown for MESSAGE_MS
