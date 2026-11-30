#include "webtime.h"
#include <HTTPClient.h>
#include <WiFi.h>
#include "clock.h"
#include "config.h"

static TaskHandle_t task;

static void requestTask(void *)
{
	static const char *keys[] = {"Date"};
	for (;;) {
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		WiFiClient client;
		HTTPClient http;
		http.setTimeout(HTTP_TIME_TIMEOUT_MS);
		http.setConnectTimeout(HTTP_TIME_TIMEOUT_MS);
		http.collectHeaders(keys, 1);
		if (!http.begin(client, HTTP_TIME_URL)) {
			Serial.println("http time: failed to start");
			continue;
		}
		int code = http.sendRequest("HEAD");
		uint32_t at = millis();
		time_t utc;
		if (code > 0 && webtimeParse(http.header("Date"), utc))
			clockOffer(utc, at);
		else if (code > 0)
			Serial.printf("http time: HTTP %d without a Date\n", code);
		else
			Serial.printf("http time: %s\n", HTTPClient::errorToString(code).c_str());
		http.end();
	}
}

void webtimeBegin()
{
	xTaskCreate(requestTask, "webtime", 6144, nullptr, 1, &task);
}

void webtimeLoop()
{
	static uint32_t upSince, lastTry;
	static bool wasUp, tried;
	bool up = WiFi.isConnected();
	if (up && !wasUp) upSince = millis();
	wasUp = up;
	if (!up || millis() - upSince < HTTP_TIME_WAIT_MS) return;  // give NTP its chance first
	if (clockNtpAge() <= NTP_STALE_S || clockSyncAge() < SYNC_PERIOD_S) return;
	if (tried && millis() - lastTry < HTTP_TIME_RETRY_MS) return;
	tried = true;
	lastTry = millis();
	xTaskNotifyGive(task);
}

bool webtimeParse(const String &date, time_t &utc)
{
	char mon[4];
	int d, y, h, m, s;
	if (sscanf(date.c_str(), "%*[^,], %d %3s %d %d:%d:%d", &d, mon, &y, &h, &m, &s) != 6) return false;
	static const char names[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
	const char *p = strstr(names, mon);
	if (strlen(mon) != 3 || !p || (p - names) % 3) return false;
	int mo = (p - names) / 3 + 1;
	if (y < 2000 || d < 1 || d > 31 || h > 23 || m > 59 || s > 60) return false;
	// Days since 1970-01-01 (Howard Hinnant's days_from_civil).
	y -= mo <= 2;
	int era = y / 400, yoe = y - era * 400;
	int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	int32_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
	utc = (time_t)days * 86400 + h * 3600 + m * 60 + s;
	return true;
}
