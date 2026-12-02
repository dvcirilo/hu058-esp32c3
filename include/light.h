// Auto-brightness from the board's LDR divider (R1 to 3V3, LDR to GND).
#pragma once
#include <Arduino.h>

void lightBegin();
float lightUpdate();    // call every LIGHT_MS, returns the brightness in mA (see FIXED_MA)
int lightMv();         // last LDR divider reading, mV
void lightDebug();      // print the last reading over serial
