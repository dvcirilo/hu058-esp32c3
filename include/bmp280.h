// Minimal BMP280 driver (also takes a BME280, humidity unused), as found next to
// the AHT20 on the AHT20 + BMP280 modules. Forced mode: start, fetch 50ms+ later.
#pragma once
#include <Arduino.h>

bool bmp280Begin();                                   // probes 0x76 and 0x77, reads the calibration
bool bmp280Start();                                   // trigger one measurement
bool bmp280Fetch(int16_t &tempX10, uint32_t &pascal); // tenths of °C, Pa
