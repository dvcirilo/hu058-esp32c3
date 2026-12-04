// Buttons (btnUp = bottom button SW2 on socket 9, btnDown = top button SW1 on socket 10):
//   normal: bottom click opens the menu, top click shows brightness, then cycles it
//   menu:   bottom saves and moves on, top adds 1 (hold to repeat, wraps around)
//   normal: hold top 2s for the min/max viewer
//   viewer: top skips ahead, bottom exits, hold bottom 2s clears the records
//   normal: hold bottom 2s to open or close the setup AP (web settings page)
//   both together: factory reset (clock settings only, the network setup stays)
//   while the alarm rings: any button stops it
// Menu: dP, colour, brightness, 12/24H, date order, C/F, temperature offset,
// alarm (mode, hour, minute), chime (on/off, from, to), year, month, day, hour,
// minute, drift. Items that don't apply are skipped. The menu closes after the last
// item or 15s without input.
#include "ui.h"
#include <OneButton.h>
#include "buzzer.h"
#include "climate.h"
#include "clock.h"
#include "config.h"
#include "net.h"
#include "panel.h"
#include "pins.h"
#include "settings.h"

enum Item : uint8_t {
	I_DP, I_COLOR, I_BRIGHT, I_1224, I_DATEFMT, I_UNIT, I_CAL,
	I_ALARM, I_AL_HOUR, I_AL_MINUTE, I_CHIME, I_CH_FROM, I_CH_TO,
	I_YEAR, I_MONTH, I_DAY, I_HOUR, I_MINUTE, I_DRIFT,
	I_END,
	I_NONE,  // normal display
};

static OneButton btnUp, btnDown;
static Item item = I_NONE;
static uint32_t lastKey, lastInc, messageUntil;
static const char *message;
static bool swallow;  // ignore the buttons until both are released
static bool ringing;
static uint32_t ringStart;
static float autoMa = 10;
static bool haveClimate;
static int16_t tempX10, rhX10;
static RtcDateTime now;
static bool timeValid;
static struct {
	uint16_t year;
	uint8_t month, day, hour, minute;
	bool changed;
} ed;  // date and time being edited

static void wrapInc(uint8_t &v, uint8_t lo, uint8_t hi)
{
	v = v >= hi ? lo : v + 1;
}

static uint8_t daysInMonth(uint16_t y, uint8_t m)
{
	static const uint8_t DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	return m == 2 && y % 4 == 0 ? 29 : DAYS[m - 1];
}

// Round tenths to the nearest whole number, symmetric around zero.
static int roundX10(int16_t v)
{
	return v >= 0 ? (v + 5) / 10 : (v - 5) / 10;
}

void uiShowMessage(const char *s)
{
	message = s;
	messageUntil = millis() + MESSAGE_MS;
}

// ---- drawing ----

static Color color()
{
	return PALETTE[settings.color];
}

static void drawText(const char *s)  // exactly 4 characters
{
	for (uint8_t b = 0; b < 4; b++) panelDigit(b, s[b], color());
}

static void hide(char *buf, uint8_t from)
{
	buf[from] = buf[from + 1] = ' ';
}

static void drawTime(uint8_t h, uint8_t m, bool hideH, bool hideM, bool colon, bool use12)
{
	bool am = h < 12;
	if (use12) h = h % 12 ? h % 12 : 12;
	char buf[5];
	snprintf_P(buf, sizeof(buf), use12 ? PSTR("%2u%02u") : PSTR("%02u%02u"), h, m);
	if (hideH) hide(buf, 0);
	if (hideM) hide(buf, 2);
	drawText(buf);
	if (colon) panelColon(color());
	if (use12 && am) panelSet(0, SEG_ANNUN, color());
}

static void drawDate(uint8_t month, uint8_t day, bool hideM, bool hideD)
{
	bool df = settings.dayFirst;
	char buf[5];
	snprintf_P(buf, sizeof(buf), PSTR("%02u%02u"), df ? day : month, df ? month : day);
	if (df ? hideD : hideM) hide(buf, 0);
	if (df ? hideM : hideD) hide(buf, 2);
	drawText(buf);
	panelSet(2, SEG_ANNUN, color());  // the dash between the digit pairs
}

static void drawTempValue(int16_t t)  // tenths of °C, shown in the chosen unit
{
	if (settings.fahrenheit) t = t * 9 / 5 + 320;
	char buf[6];
	snprintf_P(buf, sizeof(buf), PSTR("%3d%c"), roundX10(t), settings.fahrenheit ? 'F' : 'C');
	drawText(buf);
	panelSet(3, SEG_ANNUN, color());  // degree mark
}

static void drawTemp()
{
	drawTempValue(roomTempX10(tempX10));
}

static void drawHumValue(int16_t rh)  // tenths of %
{
	char buf[6];
	snprintf_P(buf, sizeof(buf), PSTR("%2drH"), min(99, roundX10(rh)));
	drawText(buf);
}

static void drawHum()
{
	drawHumValue(roomRhX10(tempX10, rhX10));
}

// ---- min/max records ----

static uint8_t viewPos;  // 0 = off, else 1..16: four screens per record
static uint32_t viewNext;

static bool recordEmpty(const Record &r)
{
	return r.ts[0] == 0;  // month 0
}

// One serial line: minmax:  T min 18.5C 11-28 06:12  T max ...  (unit and date order as set)
static void printRecords()
{
	static const char *const NAMES[NUM_RECORDS] = {"T min", "T max", "RH min", "RH max"};
	const Settings &s = settings;
	char buf[24];
	Serial.print(F("minmax:"));
	for (uint8_t i = 0; i < NUM_RECORDS; i++) {
		const Record &r = s.minmax[i];
		Serial.print(F("  "));
		Serial.print(NAMES[i]);
		if (recordEmpty(r)) {
			Serial.print(F(" --"));
			continue;
		}
		if (i <= REC_TEMP_MAX) {
			int16_t t = r.value * 5;  // tenths of °C
			if (s.fahrenheit) t = t * 9 / 5 + 320;
			snprintf_P(buf, sizeof(buf), PSTR(" %s%d.%d%c"), t < 0 ? "-" : "", abs(t) / 10, abs(t) % 10,
				s.fahrenheit ? 'F' : 'C');
		} else {
			snprintf_P(buf, sizeof(buf), PSTR(" %d%%"), r.value);
		}
		Serial.print(buf);
		uint8_t month, day, hour, minute;
		recordTime(r, month, day, hour, minute);
		snprintf_P(buf, sizeof(buf), PSTR(" %02u-%02u %02u:%02u"),
			s.dayFirst ? day : month, s.dayFirst ? month : day, hour, minute);
		Serial.print(buf);
	}
	Serial.println();
}

// Called with each new reading. Values as displayed (offset and RH correction applied).
static void updateRecords()
{
	if (!timeValid) return;  // nothing to stamp them with
	int16_t t = roomTempX10(tempX10);
	int8_t half = constrain((t >= 0 ? t + 2 : t - 2) / 5, -128, 127);  // 0.5°C steps
	int8_t rh = roundX10(roomRhX10(tempX10, rhX10));
	const int8_t vals[NUM_RECORDS] = {half, half, rh, rh};
	bool changed = false;
	for (uint8_t i = 0; i < NUM_RECORDS; i++) {
		Record &r = settings.minmax[i];
		bool isMax = i & 1;
		if (recordEmpty(r) || (isMax ? vals[i] > r.value : vals[i] < r.value)) {
			r.value = vals[i];
			recordStamp(r, now.Month(), now.Day(), now.Hour(), now.Minute());
			changed = true;
		}
	}
	if (changed) {
		settingsSave();
		printRecords();
	}
}

static void viewNextScreen()
{
	viewPos = viewPos >= 4 * NUM_RECORDS ? 0 : viewPos + 1;
	viewNext = millis() + VIEW_MS;
}

static void drawView()  // label, value, date, time for each record
{
	static const char *const LABELS[NUM_RECORDS] = {"t Lo", "t Hi", "rHLo", "rHHi"};
	uint8_t i = (viewPos - 1) / 4, part = (viewPos - 1) % 4;
	const Record &r = settings.minmax[i];
	uint8_t month, day, hour, minute;
	recordTime(r, month, day, hour, minute);
	if (part == 0) drawText(LABELS[i]);
	else if (recordEmpty(r)) drawText("----");
	else if (part == 1 && i <= REC_TEMP_MAX) drawTempValue(r.value * 5);
	else if (part == 1) drawHumValue(r.value * 10);
	else if (part == 2) drawDate(month, day, false, false);
	else drawTime(hour, minute, false, false, true, settings.hour12);
}

// The cycle runs on the clock's seconds, so each screen comes at the same seconds of
// every minute: the length divides 60 and is even, so the time (first in the cycle)
// always comes back on an even second, with the colon on. The shortest such length
// that gives the time at least TIME_S.
static uint8_t cycleLen(uint8_t n)
{
	static const uint8_t LENS[] = {2, 4, 6, 10, 12, 20, 30, 60};
	for (uint8_t l : LENS)
		if (l >= TIME_S + SCREEN_S * n) return l;
	return 60;
}

static void drawNormal()
{
	if (ringing) {  // flash the time while the alarm sounds
		if ((millis() / FLASH_MS) % 2) drawTime(now.Hour(), now.Minute(), false, false, true, settings.hour12);
		return;
	}
	uint8_t n = NUM_SCREENS[settings.displayMode];
	uint8_t len = cycleLen(n);
	uint8_t pos = now.Second() % len, first = len - SCREEN_S * n;
	uint8_t s = n && pos >= first ? SCREENS[settings.displayMode][(pos - first) / SCREEN_S] : 0xFF;
	if (s == S_DATE) drawDate(now.Month(), now.Day(), false, false);
	else if (s == S_TEMP && haveClimate) drawTemp();
	else if (s == S_HUM && haveClimate) drawHum();
	else {
		drawTime(now.Hour(), now.Minute(), false, false, now.Second() % 2 == 0, settings.hour12);
		// Alarm indicator: the degree mark at half level while the alarm is on.
		if (settings.alarmMode) {
			Color c = color();
			panelSet(3, SEG_ANNUN, {(uint8_t)((c.r + 1) / 2), (uint8_t)((c.g + 1) / 2), (uint8_t)((c.b + 1) / 2)});
		}
	}
}

// The field being edited flashes, but stays lit while the top button changes it.
static bool flashOff()
{
	return millis() - lastInc > FLASH_HOLD_MS && (millis() / FLASH_MS) % 2;
}

static void drawMenu()
{
	const Settings &s = settings;
	bool off = flashOff();
	char buf[6];
	switch (item) {
	case I_DP:
		snprintf_P(buf, sizeof(buf), PSTR("dP %u"), s.displayMode);
		if (off) buf[3] = ' ';
		drawText(buf);
		break;
	case I_COLOR:
		snprintf_P(buf, sizeof(buf), PSTR("C%3u"), s.color + 1);
		if (off) hide(buf, 2);
		drawText(buf);
		break;
	case I_BRIGHT:
		snprintf_P(buf, sizeof(buf), PSTR("br %c"), s.brightness ? '0' + s.brightness : 'A');
		if (off) buf[3] = ' ';
		drawText(buf);
		break;
	case I_1224:
		drawText(off ? "    " : s.hour12 ? "12H " : "24H ");
		break;
	case I_DATEFMT:  // a sample date that shows the order: 12-31 or 31-12
		if (!off) drawDate(12, 31, false, false);
		break;
	case I_ALARM:
		strcpy(buf, s.alarmMode == 0 ? "AL--" : s.alarmMode == 1 ? "AL 7" : "AL 5");
		if (off) hide(buf, 2);
		drawText(buf);
		break;
	case I_AL_HOUR:
	case I_AL_MINUTE:
		drawTime(s.alarmHour, s.alarmMinute, item == I_AL_HOUR && off, item == I_AL_MINUTE && off, true, false);
		break;
	case I_CHIME:
		strcpy(buf, s.chime ? "Chon" : "Ch--");
		if (off) hide(buf, 2);
		drawText(buf);
		break;
	case I_CH_FROM:
	case I_CH_TO:  // 08÷22: the colon and the dash together
		snprintf_P(buf, sizeof(buf), PSTR("%02u%02u"), s.chimeFrom, s.chimeTo);
		if (off) hide(buf, item == I_CH_FROM ? 0 : 2);
		drawText(buf);
		panelColon(color());
		panelSet(2, SEG_ANNUN, color());
		break;
	case I_UNIT:
		drawText(off ? "    " : s.fahrenheit ? "   F" : "   C");
		if (!off) panelSet(3, SEG_ANNUN, color());
		break;
	case I_CAL:
		if (off) drawText("    ");
		else drawTemp();
		break;
	case I_YEAR:
		snprintf_P(buf, sizeof(buf), PSTR("%04u"), ed.year);
		if (off) hide(buf, 2);
		drawText(buf);
		break;
	case I_MONTH:
	case I_DAY:
		drawDate(ed.month, ed.day, item == I_MONTH && off, item == I_DAY && off);
		break;
	case I_HOUR:
	case I_MINUTE:
		drawTime(ed.hour, ed.minute, item == I_HOUR && off, item == I_MINUTE && off, true, false);
		break;
	case I_DRIFT:  // d 05 / d-05 seconds per day
		snprintf_P(buf, sizeof(buf), PSTR("d%c%02u"), s.drift < 0 ? '-' : ' ', abs(s.drift));
		if (off) hide(buf, 2);
		drawText(buf);
		break;
	default:
		break;
	}
}

// ---- menu ----

static void menuExit()
{
	settingsSave();
	item = I_NONE;
}

static void menuNext()
{
	if (item == I_MINUTE && ed.changed)
		clockSetLocal(ed.year, ed.month, ed.day, ed.hour, ed.minute);
	do item = (Item)(item + 1);
	while (((item == I_AL_HOUR || item == I_AL_MINUTE) && !settings.alarmMode) ||
	       ((item == I_CH_FROM || item == I_CH_TO) && !settings.chime));
	if (item == I_END) menuExit();
}

static void menuInc()
{
	Settings &s = settings;
	switch (item) {
	case I_DP: wrapInc(s.displayMode, 0, 5); break;
	case I_COLOR: wrapInc(s.color, 0, NUM_COLORS - 1); break;
	case I_BRIGHT: wrapInc(s.brightness, 0, NUM_LEVELS); break;
	case I_1224: s.hour12 = !s.hour12; break;
	case I_DATEFMT: s.dayFirst = !s.dayFirst; break;
	case I_ALARM: wrapInc(s.alarmMode, 0, 2); break;
	case I_AL_HOUR: wrapInc(s.alarmHour, 0, 23); break;
	case I_AL_MINUTE: wrapInc(s.alarmMinute, 0, 59); break;
	case I_CHIME: s.chime = !s.chime; break;
	case I_CH_FROM: wrapInc(s.chimeFrom, 0, 23); break;
	case I_CH_TO: wrapInc(s.chimeTo, 0, 23); break;
	case I_UNIT: s.fahrenheit = !s.fahrenheit; break;
	case I_CAL: {
		int8_t step = s.fahrenheit ? 6 : 10;  // one displayed degree
		s.tempCal = s.tempCal + step > 100 ? -100 : s.tempCal + step;
		break;
	}
	case I_YEAR: ed.year = ed.year >= 2099 ? 2000 : ed.year + 1; break;
	case I_MONTH: wrapInc(ed.month, 1, 12); break;
	case I_DAY: wrapInc(ed.day, 1, daysInMonth(ed.year, ed.month)); break;
	case I_HOUR: wrapInc(ed.hour, 0, 23); break;
	case I_MINUTE: wrapInc(ed.minute, 0, 59); break;
	case I_DRIFT: s.drift = s.drift >= 58 ? -58 : s.drift + 1; break;
	default: break;
	}
	if (item >= I_YEAR && item <= I_MINUTE) ed.changed = true;
	ed.day = min(ed.day, daysInMonth(ed.year, ed.month));
	lastInc = millis();
}

// ---- buttons ----

static void onUpClick()
{
	lastKey = millis();
	if (viewPos) {
		viewPos = 0;
		return;
	}
	if (item != I_NONE) {
		menuNext();
		return;
	}
	if (timeValid) ed = {now.Year(), now.Month(), now.Day(), now.Hour(), now.Minute(), false};
	else ed = {2026, 1, 1, 0, 0, false};
	item = I_DP;
}

void uiClearRecords()
{
	memset(settings.minmax, 0, sizeof(settings.minmax));
	settingsSave();
	printRecords();
}

static void onUpHold()
{
	if (viewPos) {
		uiClearRecords();
		viewPos = 0;
		uiShowMessage("CLr ");
	} else if (item == I_NONE && !ringing) {
		if (netPortalActive()) netStopPortal();
		else netStartPortal();
	}
}

static void onDown()
{
	lastKey = millis();
	if (viewPos) {
		viewNextScreen();
		return;
	}
	if (item != I_NONE) {
		menuInc();
		return;
	}
	// First click shows the current setting, further clicks while it's shown cycle it.
	static const char *const NAMES[10] = {"br A", "br 1", "br 2", "br 3", "br 4", "br 5", "br 6", "br 7", "br 8", "br 9"};
	bool showing = (int32_t)(messageUntil - millis()) > 0 && message == NAMES[settings.brightness];
	if (showing) {
		wrapInc(settings.brightness, 0, NUM_LEVELS);
		settingsSave();
	}
	uiShowMessage(NAMES[settings.brightness]);
}

static void onDownHold()
{
	if (item != I_NONE) {
		onDown();  // auto-repeat inside the menu
	} else if (!viewPos && !ringing && btnDown.getPressedMs() >= VIEW_HOLD_MS) {
		viewPos = 0;
		viewNextScreen();  // open the viewer at the first screen
	}
}

// ---- alarm and chime ----

static void stopAlarm()
{
	ringing = false;
	buzzerAlarm(false);
}

static bool inChimeWindow(uint8_t h)
{
	uint8_t a = settings.chimeFrom, b = settings.chimeTo;
	return a <= b ? h >= a && h <= b : h >= a || h <= b;  // may wrap past midnight
}

// Once a day at DRIFT_HOUR:MINUTE:SECOND, nudge the clock by the drift setting,
// unless NTP or HTTP has been keeping it right. Remembering the day stops a negative
// correction from passing that time again.
static void checkDrift()
{
	static uint8_t lastDay;
	if (!settings.drift || now.Day() == lastDay || clockSyncFresh()) return;
	if (now.Hour() == DRIFT_HOUR && now.Minute() == DRIFT_MINUTE && now.Second() == DRIFT_SECOND) {
		lastDay = now.Day();
		clockAdjust(settings.drift);
	}
}

static void checkAlarms()  // once per second
{
	const Settings &s = settings;
	if (ringing && millis() - ringStart > ALARM_TIMEOUT) stopAlarm();
	// Act once per new minute rather than on second 0, so an NTP step across
	// second 0 can't skip an alarm. Not on the first minute seen after boot.
	static int16_t lastMinute = -1;
	int16_t minute = now.Hour() * 60 + now.Minute();
	bool first = lastMinute < 0;
	if (minute == lastMinute) return;
	lastMinute = minute;
	if (first) return;
	uint8_t dow = now.DayOfWeek();  // 0 = Sunday
	bool today = s.alarmMode == 1 || (s.alarmMode == 2 && dow >= 1 && dow <= 5);
	if (today && now.Hour() == s.alarmHour && now.Minute() == s.alarmMinute) {
		if (item != I_NONE) menuExit();
		viewPos = 0;
		ringing = true;
		ringStart = millis();
		buzzerAlarm(true);
	} else if (s.chime && now.Minute() == 0 && inChimeWindow(now.Hour()) && !ringing) {
		buzzerBeep(CHIME_MS);
	}
}

static void handleButtons()
{
	static uint32_t bothSince;
	bool up = !digitalRead(PIN_BTN_UP), down = !digitalRead(PIN_BTN_DOWN);
	if (ringing && (up || down)) {
		stopAlarm();
		swallow = true;
	}
	if (up && down) {
		if (!bothSince) bothSince = millis();
		if (!swallow && millis() - bothSince > 100) {
			swallow = true;
			settingsReset();
			settingsSave();
			printRecords();
			item = I_NONE;
			uiShowMessage("rESt");
		}
	} else {
		bothSince = 0;
	}
	if (swallow) {
		if (up || down) return;  // wait until both are released
		swallow = false;
		btnUp.reset();
		btnDown.reset();
	}
	btnUp.tick();
	btnDown.tick();
}

// ---- public ----

void uiBegin()
{
	buzzerBegin();
	buzzerBeep(POWERUP_BEEP_MS);
	btnUp.setup(PIN_BTN_UP);
	btnDown.setup(PIN_BTN_DOWN);
	btnUp.attachClick(onUpClick);
	btnUp.setPressMs(CLEAR_HOLD_MS);
	btnUp.attachLongPressStart(onUpHold);
	btnDown.attachClick(onDown);
	btnDown.setPressMs(HOLD_MS);
	btnDown.setLongPressIntervalMs(REPEAT_MS);
	btnDown.attachLongPressStart(onDownHold);
	btnDown.attachDuringLongPress(onDownHold);
	printRecords();
}

void uiSetAutoBrightness(float ma)
{
	autoMa = ma;
}

void uiSetClimate(int16_t t, int16_t rh)
{
	haveClimate = true;
	tempX10 = t;
	rhX10 = rh;
	updateRecords();
}

void uiClearClimate()
{
	haveClimate = false;
}

void uiLoop(const RtcDateTime &t, bool valid, bool newSecond)
{
	static uint32_t lastDraw;
	now = t;
	timeValid = valid;
	handleButtons();
	buzzerUpdate();
	if (newSecond) {
		checkAlarms();
		checkDrift();
	}
	if (item != I_NONE && millis() - lastKey > MENU_TIMEOUT) menuExit();
	if (viewPos && (int32_t)(millis() - viewNext) >= 0) viewNextScreen();
	panelBrightness(settings.brightness ? FIXED_MA[settings.brightness] : autoMa);

	if (millis() - lastDraw < DRAW_MS) return;
	lastDraw = millis();
	panelClear();
	if ((int32_t)(messageUntil - millis()) > 0) drawText(message);
	else if (viewPos) drawView();
	else if (item == I_NONE && !timeValid) drawText(" rtc");  // no DS1302 time and no NTP yet
	else if (item == I_NONE) drawNormal();
	else drawMenu();
	panelShow();
}
