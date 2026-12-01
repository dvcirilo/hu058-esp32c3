// AiP33628 panel driver for the HU-058 display.
// Based on misterblack1's panel-test, with the font from 3ATIVE's component:
//   https://github.com/misterblack1/HU-058_ESPHome
//   https://github.com/3ative/HU-058-WiFi-Clock
#pragma once
#include <Arduino.h>

// Per-channel level: 0 off, 1 half, 2 full (the duty for each is in config.h).
struct Color {
	uint8_t r, g, b;
};

// Segment index within a block: 0..6 = A..G, then the annunciators.
enum { SEG_ANNUN = 7, SEG_ANNUN2 = 8 };

// Blocks: 0 hour tens (AM), 1 hour ones (colon), 2 minute tens (dash),
// 3 minute ones (degree).
void panelBegin();
void panelClear();
void panelSet(uint8_t block, uint8_t seg, Color c);
void panelDigit(uint8_t block, char ch, Color c);
void panelColon(Color c);
void panelShow();                        // hand the new content to the scan
// Brightness as the average current of a full channel while its digit is scanned:
// the driver current (2.5..40.4mA) times the lit share of the slot (0.4..0.97).
static const float PANEL_MIN_MA = 1.0f, PANEL_MAX_MA = 39.3f;
void panelBrightness(float ma);
