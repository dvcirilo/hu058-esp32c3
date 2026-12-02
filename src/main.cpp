// HU-058 clock on an ESP32-C3 Super Mini. See README.md.

#include <Arduino.h>
#include <Wire.h>
#include "aht30.h"
#include "bmp280.h"
#include "climate.h"
#include "clock.h"
#include "config.h"
#include "light.h"
#include "net.h"
#include "netdiag.h"
#include "panel.h"
#include "pins.h"
#include "settings.h"
#include "thingspeak.h"
#include "ui.h"
#include "webtime.h"

Climate climate;
static uint8_t ahtMisses;  // failed reads in a row

// Both sensors are polled even when missing, so they come back if reconnected.
static void startClimate()
{
	aht30Start();
	if (climate.bmp || bmp280Begin()) climate.bmp = bmp280Start();
}

static void readClimate()
{
	int16_t t, rh;
	if (aht30Fetch(t, rh)) {
		if (ahtMisses >= SENSOR_MISSES) Serial.println("aht30: ok");
		ahtMisses = 0;
		climate.aht = true;
		climate.tempX10 = t;
		climate.rhX10 = rh;
		uiSetClimate(t, rh);
	} else if (ahtMisses < SENSOR_MISSES && ++ahtMisses == SENSOR_MISSES) {
		climate.aht = false;
		uiClearClimate();
		Serial.println("aht30: no reading");
	}
	if (climate.bmp) climate.bmp = bmp280Fetch(climate.bmpTempX10, climate.pascal);
	tsAddReading();
}

static void printStatus(const struct tm &t)
{
	int16_t tx = climate.tempX10, rx = climate.rhX10;
	Serial.printf("%04d-%02d-%02d %02d:%02d:%02d  ", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
	if (climate.aht)
		Serial.printf("T %s%d.%dC  RH %d.%d%%  ", tx < 0 ? "-" : "", abs(tx) / 10, abs(tx) % 10, rx / 10, rx % 10);
	else
		Serial.print("T --  RH --  ");
	if (climate.bmp) Serial.printf("P %.1fhPa  ", climate.pascal / 100.0f);
	lightDebug();
}

// Lists what answers on the bus: AHT20/30 at 0x38, BMP280 at 0x76 or 0x77.
static void scanI2c()
{
	Serial.print("i2c:");
	uint8_t found = 0;
	for (uint8_t a = 0x08; a < 0x78; a++) {
		Wire.beginTransmission(a);
		if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", a), found++;
	}
	Serial.println(found ? "" : " nothing answers (check power, SDA/SCL)");
}

void setup()
{
	Serial.begin(SERIAL_BAUD);
	Serial.setTxTimeoutMs(0);  // never wait for a USB host that isn't there
	panelBegin();
	lightBegin();
	settingsLoad();
	netConfigLoad();
	clockBegin();
	Wire.begin(PIN_SDA, PIN_SCL);
	Wire.setTimeOut(25);  // a stuck bus can't hang the clock
	delay(100);           // AHT30 power-up
	scanI2c();
	bool ahtOk = aht30Begin();
	Serial.println(ahtOk ? "aht30: ok" : "aht30: not found");
	if (!ahtOk) ahtMisses = SENSOR_MISSES;
	climate.bmp = bmp280Begin();
	Serial.println(climate.bmp ? "bmp280: ok" : "bmp280: not found");
	startClimate();
	uiBegin();
	tsBegin();
	webtimeBegin();
	netdiagBegin();
	netBegin();
}

void loop()
{
	static uint32_t lastLight, lastClock, lastSensor;
	static uint8_t sensorTick;
	static int lastSecond = -1;
	static RtcDateTime now;
	static bool valid;

	delay(10);
	netLoop();
	clockLoop();
	webtimeLoop();
	netdiagLoop();

	if (millis() - lastLight >= LIGHT_MS) {
		lastLight += LIGHT_MS;
		uiSetAutoBrightness(lightUpdate());
	}

	// Sensors run on their own 1s tick, so they work before the time is known.
	// Start one second before each fetch so the read never blocks.
	if (millis() - lastSensor >= 1000) {
		lastSensor += 1000;
		sensorTick = (sensorTick + 1) % SENSOR_S;
		if (sensorTick == SENSOR_S - 1) startClimate();
		if (sensorTick == 0) readClimate();
	}

	bool newSecond = false;
	if (millis() - lastClock >= CLOCK_MS) {
		lastClock = millis();
		struct tm t;
		valid = clockNow(t);
		if (valid) {
			now = RtcDateTime(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
			if (t.tm_sec != lastSecond) {
				lastSecond = t.tm_sec;
				newSecond = true;
				if ((t.tm_min * 60 + t.tm_sec) % STATUS_PRINT_S == 0) printStatus(t);
			}
		}
	}

	uiLoop(now, valid, newSecond);
}
