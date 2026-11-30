// The latest sensor readings and the values derived from them, shared by the
// display, the web page and ThingSpeak.
#pragma once
#include <Arduino.h>
#include "settings.h"

struct Climate {
	bool aht;              // temperature and humidity valid
	int16_t tempX10;       // raw AHT reading, tenths of °C
	int16_t rhX10;         // raw AHT reading, tenths of %RH
	bool bmp;              // pressure valid
	int16_t bmpTempX10;    // BMP280 temperature, tenths of °C
	uint32_t pascal;       // station pressure
};
extern Climate climate;

// Temperature with the user's offset, tenths of °C.
static inline int16_t roomTempX10(int16_t tempX10)
{
	return tempX10 + settings.tempCal;
}

// The sensor measures RH at its own temperature. When the temperature offset says
// the room is cooler or warmer, rescale RH to the room temperature: the moisture
// is the same, only the saturation vapour pressure differs (Magnus formula).
static inline int16_t roomRhX10(int16_t tempX10, int16_t rhX10)
{
	float ts = tempX10 / 10.0f, tr = roomTempX10(tempX10) / 10.0f;
	float k = expf(17.62f * ts / (243.12f + ts) - 17.62f * tr / (243.12f + tr));
	return constrain(lroundf(rhX10 * k), 0, 1000);
}

// Pressure reduced to sea level with the altitude from the web page, hPa.
static inline float seaLevelHpa(uint32_t pascal)
{
	return pascal / 100.0f / powf(1.0f - netcfg.altitude / 44330.0f, 5.255f);
}
