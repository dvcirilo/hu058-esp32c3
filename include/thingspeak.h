// Averages the readings over netcfg.tsMinutes and uploads them to ThingSpeak
// from a background task, so a slow network never stalls the clock.
//   field1 temperature °C (offset applied), field2 humidity %RH (corrected),
//   field3 pressure hPa (sea level), field4 BMP280 temperature °C
#pragma once
#include <Arduino.h>

void tsBegin();
void tsAddReading();                    // after each sensor reading, takes the values from `climate`
void tsStatus(char *buf, size_t size);  // last upload result, for the web page
