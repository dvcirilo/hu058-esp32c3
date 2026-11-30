#include "clock.h"
#include <esp_sntp.h>
#include <sys/time.h>
#include "config.h"
#include "rtc.h"
#include "settings.h"

static volatile bool ntpSynced;  // set from the lwIP task
static bool haveNtp, rtcPending;
static uint32_t ntpAt;           // millis() of the last NTP answer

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
	configTzTime(netcfg.tz, netcfg.ntp);
}

void clockLoop()
{
	if (ntpSynced) {
		ntpSynced = false;
		haveNtp = true;
		ntpAt = millis();
		rtcPending = true;
		Serial.println("ntp: synced");
	}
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

bool clockNtpFresh()
{
	return clockNtpAge() < NTP_FRESH_S;
}
