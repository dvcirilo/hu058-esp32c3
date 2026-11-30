#pragma once
#include <stdint.h>

// CRC-8, polynomial 0x31, init 0xFF (the AHT30's CRC, reused for settings).
static inline uint8_t crc8(const uint8_t *d, uint8_t n)
{
	uint8_t crc = 0xFF;
	while (n--) {
		crc ^= *d++;
		for (uint8_t i = 0; i < 8; i++)
			crc = crc & 0x80 ? (crc << 1) ^ 0x31 : crc << 1;
	}
	return crc;
}
