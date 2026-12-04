// Compile-time configuration template: every tunable value in one place.
// Copy it to config.h and edit that; git ignores config.h, so local values such as
// AP_PASSWORD stay out of the repository.
// Wiring is in pins.h.
#pragma once
#include <Arduino.h>
#include "panel.h"
#include "settings.h"

// ---- factory defaults (user settings, changed from the menu or the web page) ----
static const Settings DEFAULTS = {
	2,        // dP 2: time / temperature / humidity
	0,        // colour: red (index into PALETTE)
	0,        // brightness: auto
	0,        // 24H
	0,        // MM-DD
	0,        // °C
	0,        // chime off
	0,        // no temperature offset
	0, 7, 0,  // alarm off, 07:00
	8, 22,    // chime window 08 to 22
	0,        // no drift correction
	{},       // no min/max records
};

// ---- display ----
// Colours, per channel 0 off, 1 half, 2 full.
static const Color PALETTE[] = {
	{2, 0, 0}, {0, 2, 0}, {0, 0, 2}, {2, 2, 0}, {0, 2, 2}, {2, 0, 2},  // red green blue yellow cyan magenta
	{2, 2, 2}, {2, 1, 0}, {1, 0, 2}, {2, 0, 1}, {1, 2, 0}, {0, 1, 2},  // white orange purple pink lime azure
};
static const uint8_t NUM_COLORS = sizeof(PALETTE) / sizeof(PALETTE[0]);

// Colour balance: how long each channel is lit, in fifteenths of its lit time, at
// "full" and "half". Green and blue LEDs look much brighter than red at the same
// current, so they're turned down. Raise or lower them until white looks white.
static const uint8_t DUTY_FULL[3] = {15, 5, 5};  // red, green, blue
static const uint8_t DUTY_HALF[3] = {7, 2, 2};

// Fixed brightness levels (index 0 = auto), as the average current of a lit channel
// while its digit is scanned, PANEL_MIN_MA (1.0) .. PANEL_MAX_MA (39.3). Each level is
// 1.58x the one below, which looks evenly spaced. Up to 9 levels.
static const float FIXED_MA[] = {0, 1.0, 1.6, 2.5, 4.0, 6.3, 9.9, 15.7, 24.8, 39.3};
static const uint8_t NUM_LEVELS = sizeof(FIXED_MA) / sizeof(FIXED_MA[0]) - 1;
static_assert(NUM_LEVELS >= 1 && NUM_LEVELS <= 9, "1 to 9 fixed brightness levels");

// Screens shown by each dP setting, after the time.
enum Screen : uint8_t { S_TEMP, S_HUM, S_DATE };
static const uint8_t SCREENS[6][3] = {
	{},                       // dP 0: time
	{S_TEMP},                 // dP 1: time, temperature
	{S_TEMP, S_HUM},          // dP 2: time, temperature, humidity
	{S_DATE},                 // dP 3: time, date
	{S_TEMP, S_DATE},         // dP 4: time, temperature, date
	{S_TEMP, S_HUM, S_DATE},  // dP 5: time, temperature, humidity, date
};
static const uint8_t NUM_SCREENS[6] = {0, 1, 2, 1, 2, 3};

static const uint8_t TIME_S = 10;            // time screen in the cycle, at least (the cycle divides the minute)
static const uint8_t SCREEN_S = 2;           // each other screen in the cycle
static const uint16_t FLASH_MS = 500;        // menu field / ringing time: on and off half-period
static const uint16_t FLASH_HOLD_MS = 500;   // edited field stays lit this long after a change
static const uint16_t MESSAGE_MS = 1500;     // brightness / reset message
static const uint16_t VIEW_MS = 1500;        // each min/max viewer screen
static const uint8_t DRAW_MS = 50;           // display redraw interval
// The colon blinks with the seconds: on for even seconds, off for odd ones.

// ---- buttons ----
static const uint16_t HOLD_MS = 500;         // hold the top button this long to start repeating
static const uint16_t REPEAT_MS = 120;       // then repeat this often
static const uint16_t VIEW_HOLD_MS = 2000;   // hold top this long to open the min/max viewer
static const uint16_t CLEAR_HOLD_MS = 2000;  // hold bottom this long: clear records (viewer) / setup AP (normal)
static const uint16_t MENU_TIMEOUT = 15000;  // menu closes after this long without a press

// ---- buzzer ----
static const uint16_t BUZZER_HZ = 2000;
static const uint16_t POWERUP_BEEP_MS = 100;
static const uint16_t CHIME_MS = 120;        // hourly beep
static const uint16_t ALARM_BEEP_MS = 100;   // alarm: beeps this long,
static const uint8_t ALARM_BEEPS = 4;        // this many, ALARM_BEEP_MS apart,
static const uint16_t ALARM_CYCLE_MS = 1400; // then quiet until the cycle repeats
static const uint32_t ALARM_TIMEOUT = 60000; // alarm stops by itself

// ---- auto-brightness (light.cpp) ----
static const float LDR_PULLUP_OHM = 47000;   // R1, now to 3V3 (see README)
static const float LDR_SUPPLY_MV = 3300;
static const float LDR_BRIGHT_OHM = 850;     // LDR resistance for full brightness (strong light)
static const float LDR_DARK_OHM = 435000;    // LDR resistance for minimum brightness (dark room)
static const float LIGHT_GAMMA = 2.0;        // more of the range at the dim end
static const float AUTO_MIN_MA = 1.0, AUTO_MAX_MA = 39.3;  // see FIXED_MA
static const float LIGHT_RISE_S = 1.5;       // fade time constant when the room gets brighter
static const float LIGHT_FALL_S = 6.0;       // and when it gets darker

// ---- sampling ----
static const uint16_t LIGHT_MS = 20;         // LDR sample / auto-brightness update
static const uint16_t CLOCK_MS = 100;        // system clock poll
static const uint8_t SENSOR_S = 10;          // AHT30 / BMP280 period (the AHT self-heats if faster)
static const uint8_t SENSOR_MISSES = 6;      // failed reads in a row before temp and humidity are hidden
static const uint16_t STATUS_PRINT_S = 60;   // serial status line (time, sensors, LDR) every this many seconds

// ---- clock ----
static const uint8_t DRIFT_HOUR = 3, DRIFT_MINUTE = 30, DRIFT_SECOND = 30;  // daily, at 03:30:30
static const uint32_t SYNC_FRESH_S = 86400;  // no drift correction if NTP or HTTP set the time this recently
static const time_t MIN_VALID_TIME = 1735689600;  // 2025-01-01: anything earlier is "not set"

// ---- network ----
static const char *const DEFAULT_TZ = "<-03>3";  // POSIX TZ, here UTC-3 without DST
static const char *const DEFAULT_NTP = "pool.ntp.org";
// Also asked, after the server from the settings page. NTP asks every 3 hours.
// With NTP_FROM_DHCP, a server the network announces over DHCP (often the only one a
// school lets through) is asked first, then the settings page one and NTP_FALLBACK_1.
static const bool NTP_FROM_DHCP = true;
static const char *const NTP_FALLBACK_1 = "time.google.com";
static const char *const NTP_FALLBACK_2 = "time.cloudflare.com";
// Some networks block NTP but not HTTP. If NTP hasn't answered for NTP_STALE_S, the
// clock takes the time from the Date header of the ThingSpeak responses, or, without
// uploads, from a HEAD request to HTTP_TIME_URL. Good to about a second.
static const uint32_t NTP_STALE_S = 4 * 3600;
static const uint32_t SYNC_PERIOD_S = 3 * 3600;      // HEAD request at most this often once it works
static const char *const HTTP_TIME_URL = "http://api.thingspeak.com/";
static const uint32_t HTTP_TIME_WAIT_MS = 30000;     // after WiFi connects, before the first request
static const uint32_t HTTP_TIME_RETRY_MS = 300000;   // after a failed request
static const uint16_t HTTP_TIME_TIMEOUT_MS = 8000;
static const uint16_t DEFAULT_TS_MINUTES = 5;
static const char *const AP_PREFIX = "HU-058-";  // setup AP name, plus 4 hex digits of the MAC
static const char *const AP_PASSWORD = "";       // default AP password: empty = open, else 8-63 characters
static const uint32_t AP_IDLE_MS = 600000;       // setup AP closes after 10 min without a page load
static const uint32_t AP_LINGER_MS = 60000;      // and 1 min after it got the clock online
static const uint32_t WIFI_RETRY_MS = 30000;     // restart the connection if down this long
// Many C3 Super Minis have a poor antenna match and connect better at lower power.
static const int8_t WIFI_TX_QDBM = 34;           // quarter dBm: 34 = 8.5dBm, 78 = 19.5dBm (max)
// Network check on serial: after WiFi connects, look up and ask each NTP server and
// open an HTTP connection to NET_DIAG_HOST, printing how far each one gets. Repeats
// while NTP isn't answering. Off once the network is known to work.
static const bool NET_DIAG = true;
static const char *const NET_DIAG_HOST = "api.thingspeak.com";
static const uint32_t NET_DIAG_WAIT_MS = 10000;     // after WiFi connects
static const uint32_t NET_DIAG_PERIOD_MS = 600000;  // repeat while NTP hasn't answered
static const uint16_t NET_DIAG_TIMEOUT_MS = 5000;   // per step

// ---- ThingSpeak ----
static const char *const TS_URL = "http://api.thingspeak.com/update";
static const uint16_t TS_TIMEOUT_MS = 8000;

// ---- serial ----
static const uint32_t SERIAL_BAUD = 115200;
