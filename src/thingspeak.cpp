#include "thingspeak.h"
#include <HTTPClient.h>
#include <WiFi.h>
#include "climate.h"
#include "clock.h"
#include "config.h"
#include "light.h"
#include "settings.h"
#include "webtime.h"

struct Upload {
	char key[sizeof(NetConfig::tsKey)];
	bool aht, bmp, ntp;
	float temp, rh, hpa, bmpTemp, rssi, ldrMv;
	uint32_t ntpMin;  // minutes since NTP last answered
};

static QueueHandle_t queue;
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static char status[64] = "no upload yet";

// Running sums since the last upload.
static uint32_t periodStart;
static uint16_t nAht, nBmp, nRssi, nLdr;
static float sumT, sumRh, sumP, sumBt, sumRssi, sumLdr;

static void setStatus(const char *s)
{
	portENTER_CRITICAL(&mux);
	strlcpy(status, s, sizeof(status));
	portEXIT_CRITICAL(&mux);
}

static void uploadTask(void *)
{
	Upload u;
	for (;;) {
		if (xQueueReceive(queue, &u, portMAX_DELAY) != pdTRUE) continue;
		String url = String(TS_URL) + "?api_key=" + u.key;
		if (u.aht) url += "&field1=" + String(u.temp, 1) + "&field2=" + String(u.rh, 1);
		if (u.bmp) url += "&field3=" + String(u.hpa, 1) + "&field4=" + String(u.bmpTemp, 1);
		url += "&field5=" + String(u.rssi, 0);
		if (u.ntp) url += "&field6=" + String(u.ntpMin);
		url += "&field7=" + String(u.ldrMv, 0);

		WiFiClient client;
		HTTPClient http;
		http.setTimeout(TS_TIMEOUT_MS);
		http.setConnectTimeout(TS_TIMEOUT_MS);
		static const char *keys[] = {"Date"};
		http.collectHeaders(keys, 1);
		char msg[64];
		struct tm now;
		char when[8] = "";
		if (clockNow(now)) strftime(when, sizeof(when), "%H:%M", &now);
		if (!http.begin(client, url)) {
			snprintf(msg, sizeof(msg), "%s failed to start", when);
		} else {
			int code = http.GET();
			uint32_t at = millis();
			time_t utc;
			if (code > 0 && webtimeParse(http.header("Date"), utc)) clockOffer(utc, at);  // used if NTP fails
			String body = code > 0 ? http.getString() : String();
			http.end();
			// ThingSpeak answers 200 with the new entry number, or "0" if it refused
			// the update (wrong key, or faster than the channel allows).
			if (code == 200 && body.toInt() > 0)
				snprintf(msg, sizeof(msg), "%s ok, entry %ld", when, body.toInt());
			else if (code == 200)
				snprintf(msg, sizeof(msg), "%s refused (key or rate limit)", when);
			else if (code > 0)
				snprintf(msg, sizeof(msg), "%s HTTP %d", when, code);
			else
				snprintf(msg, sizeof(msg), "%s %s", when, HTTPClient::errorToString(code).c_str());
		}
		Serial.printf("thingspeak: %s\n", msg);
		setStatus(msg);
	}
}

void tsBegin()
{
	queue = xQueueCreate(1, sizeof(Upload));
	xTaskCreate(uploadTask, "thingspeak", 8192, nullptr, 1, nullptr);
	periodStart = millis();
}

void tsAddReading()
{
	if (climate.aht) {
		sumT += roomTempX10(climate.tempX10) / 10.0f;
		sumRh += roomRhX10(climate.tempX10, climate.rhX10) / 10.0f;
		nAht++;
	}
	if (climate.bmp) {
		sumP += seaLevelHpa(climate.pascal);
		sumBt += climate.bmpTempX10 / 10.0f;
		nBmp++;
	}
	sumLdr += lightMv();
	nLdr++;
	if (WiFi.isConnected()) {
		sumRssi += WiFi.RSSI();
		nRssi++;
	}
	if (!netcfg.tsMinutes || millis() - periodStart < netcfg.tsMinutes * 60000UL) return;

	if (netcfg.tsKey[0] && WiFi.isConnected() && (nAht || nBmp) && nRssi) {
		Upload u = {};
		strlcpy(u.key, netcfg.tsKey, sizeof(u.key));
		u.aht = nAht;
		u.bmp = nBmp;
		if (nAht) u.temp = sumT / nAht, u.rh = sumRh / nAht;
		if (nBmp) u.hpa = sumP / nBmp, u.bmpTemp = sumBt / nBmp;
		u.rssi = sumRssi / nRssi;
		u.ldrMv = sumLdr / nLdr;
		uint32_t age = clockNtpAge();
		u.ntp = age != UINT32_MAX;
		u.ntpMin = age / 60;
		xQueueOverwrite(queue, &u);
	}
	periodStart = millis();
	nAht = nBmp = nRssi = nLdr = 0;
	sumT = sumRh = sumP = sumBt = sumRssi = sumLdr = 0;
}

void tsStatus(char *buf, size_t size)
{
	if (!netcfg.tsKey[0] || !netcfg.tsMinutes) {
		strlcpy(buf, "off", size);
		return;
	}
	portENTER_CRITICAL(&mux);
	strlcpy(buf, status, size);
	portEXIT_CRITICAL(&mux);
}
