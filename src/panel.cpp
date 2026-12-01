#include "panel.h"
#include "config.h"
#include "pins.h"
#include <soc/gpio_reg.h>
#include <string.h>

// COM pairs in scan order (https://github.com/misterblack1/HU-058_ESPHome/blob/main/docs/display-map.md).
// DRAM_ATTR: the scan interrupt also runs while the flash cache is off (NVS writes).
static DRAM_ATTR const uint8_t COM_SEQ[4] = {0x30, 0x0C, 0x03, 0xC0};

// Each digit is one driver plus two COM pairs (indices into COM_SEQ).
struct Block {
	uint8_t drv, comLo, comHi;
};
static const Block BLOCKS[4] = {
	{0, 0, 3},  // hour tens,   COM 0x30 / 0xC0
	{0, 2, 1},  // hour ones,   COM 0x03 / 0x0C
	{1, 0, 3},  // minute tens, COM 0x30 / 0xC0
	{1, 2, 1},  // minute ones, COM 0x03 / 0x0C
};

// Segment -> (side, LED). Side 0 is COM low, 1 is COM high.
static const uint8_t SEGMAP[9][2] = {
	{1, 5}, {1, 4}, {1, 3}, {1, 2}, {0, 5}, {0, 4}, {0, 3},  // A..G
	{1, 1},                                                  // annunciator
	{0, 1},                                                  // lower colon dot
};

// The current field is bit reversed on the wire (https://github.com/misterblack1/HU-058_ESPHome/blob/main/docs/aip33628-protocol.md).
static const uint8_t REV4[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};

static Color level[2][4][6];                 // [driver][COM pair][LED 1..5]
static DRAM_ATTR volatile uint16_t ss[2][4][3];  // [driver][COM pair][bit plane]
static DRAM_ATTR volatile uint8_t currentWire = 0xD;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static hw_timer_t *timer;

static const uint32_t M_CLK = 1u << PIN_DISP1_CLK, M_DATA = 1u << PIN_DISP1_DATA;
static const uint32_t M_CLK1 = 1u << PIN_DISP2_CLK, M_DATA1 = 1u << PIN_DISP2_DATA;
static const uint32_t M_CLKS = M_CLK | M_CLK1;
static const uint32_t M_DATAS = M_DATA | M_DATA1;

#define PORT_SET(m) REG_WRITE(GPIO_OUT_W1TS_REG, (m))
#define PORT_CLR(m) REG_WRITE(GPIO_OUT_W1TC_REG, (m))

// Clock one 30-bit frame into both drivers at once and latch it. Data only
// changes while CLK is low. The latch is a DATA rising edge with CLK high.
// Each register write takes longer than the driver's 16ns minimum pulse, so no padding.
static void IRAM_ATTR sendFrames(uint32_t f0, uint32_t f1)
{
	PORT_CLR(M_CLKS | M_DATAS);
	for (uint8_t i = 0; i < 30; i++) {
		uint32_t set = 0;
		if (f0 & 1) set |= M_DATA;
		if (f1 & 1) set |= M_DATA1;
		PORT_CLR(M_DATAS & ~set);
		PORT_SET(set);
		PORT_SET(M_CLKS);
		if (i < 29) PORT_CLR(M_CLKS);
		f0 >>= 1;
		f1 >>= 1;
	}
	PORT_CLR(M_DATAS);  // CLK still high after the last bit
	PORT_SET(M_DATAS);  // latch
	PORT_CLR(M_DATAS);
	PORT_CLR(M_CLKS);
}

// Each COM pair gets 7 ticks of 86us, split into bit planes of 4, 2 and 1 ticks, so a
// channel can be lit for 0..7 sevenths of its slot. 28 ticks = 2.4ms per cycle, 415Hz.
// A frame is only sent when a plane starts; the other ticks return at once.
static const uint32_t TICK_US = 86;
static void IRAM_ATTR scanTick()
{
	static DRAM_ATTR uint8_t tick = 0;
	uint8_t ci = tick / 7, slot = tick % 7;
	tick = tick == 27 ? 0 : tick + 1;
	uint8_t plane;
	if (slot == 0) plane = 2;       // ticks 0..3, weight 4
	else if (slot == 4) plane = 1;  // ticks 4..5, weight 2
	else if (slot == 6) plane = 0;  // tick 6, weight 1
	else return;
	uint32_t hdr = ((uint32_t)COM_SEQ[ci] << 16) | ((uint32_t)currentWire << 24);
	sendFrames(hdr | ss[0][ci][plane], hdr | ss[1][ci][plane]);
}

void panelBegin()
{
	const uint8_t pins[4] = {PIN_DISP1_CLK, PIN_DISP1_DATA, PIN_DISP2_CLK, PIN_DISP2_DATA};
	for (uint8_t p : pins) {
		digitalWrite(p, LOW);
		pinMode(p, OUTPUT);
	}
	delay(10);  // the drivers ignore anything in the first 200us after power-up
	panelClear();
	panelShow();
	timer = timerBegin(0, 80, true);  // 80MHz APB / 80 = 1us ticks
	// IRAM interrupt: the scan keeps going while flash writes turn the cache off.
	timerAttachInterruptFlag(timer, scanTick, false, ESP_INTR_FLAG_IRAM);
	timerAlarmWrite(timer, TICK_US, true);
	timerAlarmEnable(timer);
}

void panelClear()
{
	memset(level, 0, sizeof(level));
}

static void panelRaw(uint8_t drv, uint8_t com, uint8_t led, Color c)
{
	level[drv][com][led] = c;
}

void panelSet(uint8_t block, uint8_t seg, Color c)
{
	const Block &b = BLOCKS[block];
	panelRaw(b.drv, SEGMAP[seg][0] ? b.comHi : b.comLo, SEGMAP[seg][1], c);
}

// Seven segment font, bit 0 = A .. bit 6 = G. Letters from 3ATIVE's HU-058-WiFi-Clock,
// MIT License, Copyright (c) 2026 The Dave.
static uint8_t glyphExact(char c)
{
	switch (c) {
	case '0': return 0b0111111;
	case '1': return 0b0000110;
	case '2': return 0b1011011;
	case '3': return 0b1001111;
	case '4': return 0b1100110;
	case '5': return 0b1101101;
	case '6': return 0b1111101;
	case '7': return 0b0000111;
	case '8': return 0b1111111;
	case '9': return 0b1101111;
	case 'A': return 0b1110111;
	case 'b': return 0b1111100;
	case 'C': return 0b0111001;
	case 'c': return 0b1011000;
	case 'd': return 0b1011110;
	case 'E': return 0b1111001;
	case 'F': return 0b1110001;
	case 'G': return 0b0111101;
	case 'g': return 0b1101111;
	case 'H': return 0b1110110;
	case 'h': return 0b1110100;
	case 'I': return 0b0110000;
	case 'i': return 0b0010000;
	case 'J': return 0b0011110;
	case 'L': return 0b0111000;
	case 'l': return 0b0110000;
	case 'N': return 0b0110111;
	case 'n': return 0b1010100;
	case 'O': return 0b0111111;
	case 'o': return 0b1011100;
	case 'P': return 0b1110011;
	case 'q': return 0b1100111;
	case 'r': return 0b1010000;
	case 'S': return 0b1101101;
	case 't': return 0b1111000;
	case 'U': return 0b0111110;
	case 'u': return 0b0011100;
	case 'y': return 0b1101110;
	case '-': return 0b1000000;
	case '_': return 0b0001000;
	case '=': return 0b1001000;
	case '*': return 0b1100011;  // degree sign
	default:  return 0;
	}
}

// Case is forgiving: fall back to the other case if only that one exists.
static uint8_t glyph(char c)
{
	uint8_t g = glyphExact(c);
	if (!g && isalpha(c)) g = glyphExact(isupper(c) ? tolower(c) : toupper(c));
	return g;
}

void panelDigit(uint8_t block, char ch, Color c)
{
	uint8_t bits = glyph(ch);
	for (uint8_t s = 0; s < 7; s++)
		panelSet(block, s, (bits >> s) & 1 ? c : Color{0, 0, 0});
}

void panelColon(Color c)
{
	panelSet(1, SEG_ANNUN, c);
	panelSet(1, SEG_ANNUN2, c);
}

// Turn each channel's level (off, half, full) into a duty out of 7 (DUTY_HALF /
// DUTY_FULL, which balance the colours) and spread it over the three bit planes.
void panelShow()
{
	uint16_t next[2][4][3];
	for (uint8_t d = 0; d < 2; d++) {
		for (uint8_t ci = 0; ci < 4; ci++) {
			uint16_t planes[3] = {};
			for (uint8_t led = 1; led <= 5; led++) {
				const Color &c = level[d][ci][led];
				uint8_t base = 3 * led - 2;  // SEG blue, green, red
				const uint8_t lv[3] = {c.b, c.g, c.r};
				for (uint8_t ch = 0; ch < 3; ch++) {
					uint8_t rgb = 2 - ch;  // DUTY_* are red, green, blue
					uint8_t duty = lv[ch] >= 2 ? DUTY_FULL[rgb] : lv[ch] ? DUTY_HALF[rgb] : 0;
					for (uint8_t p = 0; p < 3; p++)
						if (duty & (1 << p)) planes[p] |= 1u << (base + ch);
				}
			}
			memcpy(next[d][ci], planes, sizeof(planes));
		}
	}
	portENTER_CRITICAL(&mux);
	memcpy((void *)ss, next, sizeof(next));
	portEXIT_CRITICAL(&mux);
}

void panelBrightness(uint8_t step)
{
	currentWire = REV4[step & 0xF];
}
