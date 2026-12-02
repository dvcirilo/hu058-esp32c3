#include "clock.h"
#include <esp_sntp.h>
#include <sys/time.h>
#include "config.h"
#include "rtc.h"
#include "settings.h"

static volatile bool ntpSynced;  // set from the lwIP task
static bool dhcpNtp;             // slot 0 holds a server announced by DHCP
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
	sntp_setoperatingmode(SNTP_OPMODE_POLL);
	sntp_servermode_dhcp(NTP_FROM_DHCP);  // before the first DHCP lease
	clockOffline();
}

// lwIP's SNTP has three slots. A DHCP lease (and every renewal) that announces a
// server puts it in slot 0 by address and empties slots 1 and 2. sntp keeps the
// name pointers; netcfg and the constants are static, so that's safe.
static bool dhcpInSlot0()
{
	const ip_addr_t *a = sntp_getserver(0);
	return !sntp_getservername(0) && a && !ip_addr_isany(a);
}

static void setNames()
{
	if (dhcpNtp) {
		sntp_setservername(1, netcfg.ntp);
		sntp_setservername(2, NTP_FALLBACK_1);
	} else {
		sntp_setservername(0, netcfg.ntp);
		sntp_setservername(1, NTP_FALLBACK_1);
		sntp_setservername(2, NTP_FALLBACK_2);
	}
}

void clockConfigure()
{
	setenv("TZ", netcfg.tz, 1);
	tzset();
	if (sntp_enabled()) sntp_stop();
	dhcpNtp = dhcpInSlot0();
	setNames();
	if (dhcpNtp) {
		char ip[16];
		clockDhcpNtp(ip, sizeof(ip));
		Serial.printf("ntp: DHCP announced %s\n", ip);
	}
	Serial.print("ntp: asking");
	char name[64];
	for (uint8_t i = 0; i < 3; i++)
		if (clockNtpServer(i, name, sizeof(name))) Serial.printf(" %s", name);
	Serial.println(", in that order");
	sntp_init();
}

bool clockNtpServer(uint8_t i, char *buf, size_t size)
{
	const char *name = sntp_getservername(i);
	if (name) {
		strlcpy(buf, name, size);
		return true;
	}
	const ip_addr_t *a = sntp_getserver(i);
	if (!a || ip_addr_isany(a)) return false;
	ipaddr_ntoa_r(a, buf, size);
	return true;
}

void clockOffline()
{
	dhcpNtp = false;
	setNames();
}

bool clockDhcpNtp(char *buf, size_t size)
{
	if (!dhcpNtp) return false;
	ipaddr_ntoa_r(sntp_getserver(0), buf, size);
	return true;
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
	// A lease (renewal) announced a server and cleared slots 1 and 2: put the names back.
	if (!sntp_getservername(1)) {
		dhcpNtp = dhcpInSlot0();
		setNames();
	}
	if (ntpSynced) {
		ntpSynced = false;
		haveNtp = true;
		ntpAt = millis();
		haveSync = true;
		syncAt = ntpAt;
		syncSource = "NTP";
		rtcPending = true;
		// SNTP asks one server at a time and moves on when it doesn't answer; bit 0 of
		// a server's reachability is set when its last request was answered.
		char name[64] = "?";
		for (uint8_t i = 0; i < 3; i++)
			if ((sntp_getreachability(i) & 1) && clockNtpServer(i, name, sizeof(name))) break;
		Serial.printf("ntp: synced from %s\n", name);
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
