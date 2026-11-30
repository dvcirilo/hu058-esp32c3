// Passive buzzer LS1, driven through PNP Q1 (base via R5 from GPIO2): low = on.
#pragma once
#include <Arduino.h>

void buzzerBegin();
void buzzerBeep(uint16_t ms);  // one beep (chime)
void buzzerAlarm(bool on);     // repeating beep-beep pattern
void buzzerUpdate();           // call often
