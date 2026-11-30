// User settings, min/max records and network configuration, kept in flash (NVS).
#pragma once
#include <Arduino.h>

// A min or max record: 1-byte value + 3-byte packed timestamp. month == 0 means empty.
struct Record {
	int8_t value;    // temperature in 0.5°C steps, or humidity in whole %
	uint8_t ts[3];   // month, day, hour, minute (see recordStamp / recordTime)
};
enum { REC_TEMP_MIN, REC_TEMP_MAX, REC_HUM_MIN, REC_HUM_MAX, NUM_RECORDS };

struct Settings {
	uint8_t displayMode;  // dP 0..5, which screens the cycle shows
	uint8_t color;        // palette index
	uint8_t brightness;   // 0 auto, 1..5 fixed
	uint8_t hour12 : 1;   // 0 = 24H, 1 = 12H
	uint8_t dayFirst : 1; // 0 = MM-DD, 1 = DD-MM
	uint8_t fahrenheit : 1;
	uint8_t chime : 1;    // hourly beep
	int8_t tempCal;       // tenths of °C added to the reading
	uint8_t alarmMode;    // 0 off, 1 every day, 2 Mon-Fri
	uint8_t alarmHour, alarmMinute;
	uint8_t chimeFrom, chimeTo;  // hours it may chime, inclusive, may wrap past midnight
	int8_t drift;         // seconds added once a day, -58..58 (negative if the clock runs fast)
	Record minmax[NUM_RECORDS];  // not a setting, but stored with them
};

// Set from the setup AP's web page only. Strings are always NUL terminated.
struct NetConfig {
	char ssid[33];
	char pass[65];
	char apPass[64];      // setup AP password, empty = open
	char tz[65];          // POSIX TZ string
	char ntp[65];         // NTP server
	char tsKey[24];       // ThingSpeak write API key, empty = off
	uint16_t tsMinutes;   // ThingSpeak upload period, 0 = off
	int16_t altitude;     // metres, for the sea-level pressure
};

extern Settings settings;
extern NetConfig netcfg;

void settingsLoad();   // defaults if nothing is stored or it's from another version
void settingsSave();   // writes only if something changed
void settingsReset();  // factory defaults, records cleared (not saved)
void netConfigLoad();
void netConfigSave();

// Timestamps: month (4 bits), day (5), hour (5), minute (6), no year.
void recordStamp(Record &r, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute);
void recordTime(const Record &r, uint8_t &month, uint8_t &day, uint8_t &hour, uint8_t &minute);
