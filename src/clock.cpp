#include "clock.h"
#include <esp_sntp.h>
#include <sys/time.h>
#include "config.h"
#include "rtc.h"
#include "settings.h"

static volatile bool ntpSynced;  // set from the lwIP task
static bool haveNtp, haveSync, rtcPending;
static uint32_t ntpAt, syncAt;   // millis() of the last NTP answer / NTP or HTTP sync
static const char *syncSource = "";

// An HTTP Date handed over from another task.
static portMUX_TYPE offerMux = portMUX_INITIALIZER_UNLOCKED;
static bool offered;
static time_t offerUtc;
static uint32_t offerAt;

static void onNtpSync(struct timeval *)
{
	ntpSynced = true;
}

void clockBegin()
{
	setenv("TZ", netcfg.tz, 1);
	tzset();
	time_t t;
	if (rtcBegin() && rtcRead(t)) {
		struct timeval tv = {t, 0};
		settimeofday(&tv, nullptr);
	}
	sntp_set_time_sync_notification_cb(onNtpSync);
}

void clockConfigure()
{
	// sntp keeps the pointer, and netcfg is static, so this is safe.
	configTzTime(netcfg.tz, netcfg.ntp, NTP_FALLBACK_1, NTP_FALLBACK_2);
}

void clockOffer(time_t utc, uint32_t atMs)
{
	portENTER_CRITICAL(&offerMux);
	offered = true;
	offerUtc = utc;
	offerAt = atMs;
	portEXIT_CRITICAL(&offerMux);
}

// Used only while NTP is failing. The Date header is whole seconds, so assume the
// middle of the second, and leave the clock alone if it's already within a second.
static void applyOffer(time_t utc, uint32_t atMs)
{
	if (utc < MIN_VALID_TIME || clockNtpAge() <= NTP_STALE_S) return;
	int64_t ms = (int64_t)utc * 1000 + 500 + (millis() - atMs);
	struct timeval tv;
	gettimeofday(&tv, nullptr);
	int64_t diff = ms - ((int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000);
	if (diff <= -1000 || diff >= 1000) {
		tv.tv_sec = ms / 1000;
		tv.tv_usec = ms % 1000 * 1000;
		settimeofday(&tv, nullptr);
		rtcPending = true;
		Serial.printf("http time: set, %+lld ms\n", diff);
	} else {
		Serial.printf("http time: ok, %+lld ms\n", diff);
	}
	haveSync = true;
	syncAt = millis();
	syncSource = "HTTP";
}

void clockLoop()
{
	if (ntpSynced) {
		ntpSynced = false;
		haveNtp = true;
		ntpAt = millis();
		haveSync = true;
		syncAt = ntpAt;
		syncSource = "NTP";
		rtcPending = true;
		Serial.println("ntp: synced");
	}
	bool got = false;
	time_t utc;
	uint32_t at;
	portENTER_CRITICAL(&offerMux);
	if (offered) {
		got = true;
		offered = false;
		utc = offerUtc;
		at = offerAt;
	}
	portEXIT_CRITICAL(&offerMux);
	if (got) applyOffer(utc, at);
	// The DS1302 has whole seconds only: write just after a second starts.
	if (rtcPending) {
		struct timeval tv;
		gettimeofday(&tv, nullptr);
		if (tv.tv_sec >= MIN_VALID_TIME && tv.tv_usec < 50000) {
			rtcWrite(tv.tv_sec);
			rtcPending = false;
		}
	}
}

bool clockNow(struct tm &local)
{
	time_t t = time(nullptr);
	if (t < MIN_VALID_TIME) return false;
	localtime_r(&t, &local);
	return true;
}

void clockSetLocal(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute)
{
	struct tm tm = {};
	tm.tm_year = year - 1900;
	tm.tm_mon = month - 1;
	tm.tm_mday = day;
	tm.tm_hour = hour;
	tm.tm_min = minute;
	tm.tm_isdst = -1;  // let the time zone rules decide
	struct timeval tv = {mktime(&tm), 0};
	settimeofday(&tv, nullptr);
	rtcPending = true;
}

void clockAdjust(int32_t seconds)
{
	struct timeval tv;
	gettimeofday(&tv, nullptr);
	tv.tv_sec += seconds;
	settimeofday(&tv, nullptr);
	rtcPending = true;
}

uint32_t clockNtpAge()
{
	return haveNtp ? (millis() - ntpAt) / 1000 : UINT32_MAX;
}

uint32_t clockSyncAge()
{
	return haveSync ? (millis() - syncAt) / 1000 : UINT32_MAX;
}

bool clockSyncFresh()
{
	return clockSyncAge() < SYNC_FRESH_S;
}

const char *clockSyncSource()
{
	return syncSource;
}
