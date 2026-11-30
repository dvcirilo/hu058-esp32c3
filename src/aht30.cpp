#include "aht30.h"
#include <Wire.h>
#include "crc8.h"

static const uint8_t ADDR = 0x38;

// Wire.begin() is done in main, the bus is shared with the BMP280.
bool aht30Begin()
{
	if (Wire.requestFrom(ADDR, (uint8_t)1) != 1) return false;
	if (Wire.read() & 0x08) return true;  // calibrated (always on the AHT30)
	// AHT20 not calibrated after power-up: send the init command.
	Wire.beginTransmission(ADDR);
	Wire.write(0xBE);
	Wire.write(0x08);
	Wire.write(0x00);
	bool ok = Wire.endTransmission() == 0;
	delay(10);
	return ok;
}

bool aht30Start()
{
	Wire.beginTransmission(ADDR);
	Wire.write(0xAC);
	Wire.write(0x33);
	Wire.write(0x00);
	return Wire.endTransmission() == 0;
}

bool aht30Fetch(int16_t &tempX10, int16_t &rhX10)
{
	uint8_t d[7];
	if (Wire.requestFrom(ADDR, (uint8_t)7) != 7) return false;
	for (uint8_t i = 0; i < 7; i++) d[i] = Wire.read();
	if ((d[0] & 0x80) || crc8(d, 6) != d[6]) return false;  // busy or corrupt

	// 20-bit raw values: RH = raw / 2^20 * 100, T = raw / 2^20 * 200 - 50.
	uint32_t rh = ((uint32_t)d[1] << 12) | ((uint32_t)d[2] << 4) | (d[3] >> 4);
	uint32_t t = ((uint32_t)(d[3] & 0x0F) << 16) | ((uint32_t)d[4] << 8) | d[5];
	rhX10 = ((uint64_t)rh * 1000) >> 20;
	tempX10 = (int16_t)(((uint64_t)t * 2000) >> 20) - 500;
	return true;
}
