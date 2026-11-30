// DS1302 on the clock board, through Makuna's Rtc library. Holds UTC, as a
// backup for the system clock across power cuts.
#pragma once
#include <time.h>

bool rtcBegin();              // trickle charger off, clock running; false if no valid time
bool rtcRead(time_t &utc);    // false if the chip doesn't answer or holds no valid time
void rtcWrite(time_t utc);
