// Compensation formulas from the Bosch BMP280 datasheet, section 8.2 (integer versions).
#include "bmp280.h"
#include <Wire.h>

enum : uint8_t {
	REG_CALIB = 0x88, REG_ID = 0xD0, REG_STATUS = 0xF3, REG_CTRL = 0xF4, REG_CONFIG = 0xF5, REG_DATA = 0xF7,
};

static uint8_t addr;
static uint16_t T1, P1;
static int16_t T2, T3, P2, P3, P4, P5, P6, P7, P8, P9;

static bool readRegs(uint8_t reg, uint8_t *buf, uint8_t n)
{
	Wire.beginTransmission(addr);
	Wire.write(reg);
	if (Wire.endTransmission(false) != 0) return false;
	if (Wire.requestFrom(addr, n) != n) return false;
	for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
	return true;
}

static bool writeReg(uint8_t reg, uint8_t v)
{
	Wire.beginTransmission(addr);
	Wire.write(reg);
	Wire.write(v);
	return Wire.endTransmission() == 0;
}

bool bmp280Begin()
{
	static const uint8_t ADDRS[2] = {0x76, 0x77};
	for (uint8_t a : ADDRS) {
		addr = a;
		uint8_t id;
		if (!readRegs(REG_ID, &id, 1) || (id != 0x58 && id != 0x60)) continue;  // BMP280 / BME280
		uint8_t c[24];
		if (!readRegs(REG_CALIB, c, 24)) return false;
		auto u16 = [&](uint8_t i) { return (uint16_t)(c[i] | c[i + 1] << 8); };
		T1 = u16(0); T2 = u16(2); T3 = u16(4);
		P1 = u16(6); P2 = u16(8); P3 = u16(10); P4 = u16(12); P5 = u16(14);
		P6 = u16(16); P7 = u16(18); P8 = u16(20); P9 = u16(22);
		return writeReg(REG_CONFIG, 0x00);  // no IIR filter
	}
	return false;
}

bool bmp280Start()
{
	// Temperature x2, pressure x16 (ultra high resolution, ~44ms), forced mode.
	return writeReg(REG_CTRL, 0b010 << 5 | 0b101 << 2 | 0b01);
}

bool bmp280Fetch(int16_t &tempX10, uint32_t &pascal)
{
	uint8_t s, d[6];
	if (!readRegs(REG_STATUS, &s, 1) || (s & 0x08)) return false;  // still measuring
	if (!readRegs(REG_DATA, d, 6)) return false;
	int32_t adcP = (int32_t)d[0] << 12 | d[1] << 4 | d[2] >> 4;
	int32_t adcT = (int32_t)d[3] << 12 | d[4] << 4 | d[5] >> 4;
	if (adcT == 0x80000) return false;  // no measurement yet (reset value)

	int32_t v1 = ((((adcT >> 3) - ((int32_t)T1 << 1))) * T2) >> 11;
	int32_t v2 = (((((adcT >> 4) - (int32_t)T1) * ((adcT >> 4) - (int32_t)T1)) >> 12) * T3) >> 14;
	int32_t tFine = v1 + v2;
	tempX10 = ((tFine * 5 + 128) >> 8) / 10;  // datasheet gives hundredths

	int64_t p1 = (int64_t)tFine - 128000;
	int64_t p2 = p1 * p1 * P6;
	p2 += (p1 * P5) << 17;
	p2 += (int64_t)P4 << 35;
	p1 = ((p1 * p1 * P3) >> 8) + ((p1 * P2) << 12);
	p1 = ((((int64_t)1) << 47) + p1) * P1 >> 33;
	if (p1 == 0) return false;
	int64_t p = 1048576 - adcP;
	p = (((p << 31) - p2) * 3125) / p1;
	p1 = ((int64_t)P9 * (p >> 13) * (p >> 13)) >> 25;
	p2 = ((int64_t)P8 * p) >> 19;
	p = ((p + p1 + p2) >> 8) + ((int64_t)P7 << 4);
	pascal = (uint32_t)(p >> 8);  // p is Pa in Q24.8
	return true;
}
