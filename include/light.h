// Auto-brightness from the board's LDR divider (R1 to 3V3, LDR to GND).
#pragma once
#include <Arduino.h>

void lightBegin();
uint8_t lightUpdate();  // call every 100ms, returns the current step 0..15
void lightDebug();      // print the last reading over serial
