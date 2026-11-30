// Minimal AHT30 / AHT20 driver on hardware I2C (Wire). Non-blocking: start a
// measurement, fetch the result at least 80ms later.
#pragma once
#include <Arduino.h>

bool aht30Begin();                                  // true if the sensor answers, 100ms after power-up
bool aht30Start();                                  // trigger a measurement
bool aht30Fetch(int16_t &tempX10, int16_t &rhX10);  // tenths of °C and %RH, CRC checked
