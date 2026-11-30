#include "rtc.h"
#include <RtcDS1302.h>
#include "config.h"
#include "pins.h"

static ThreeWire rtcWire(PIN_RTC_IO, PIN_RTC_SCLK, PIN_RTC_CE);
static RtcDS1302<ThreeWire> rtc(rtcWire);

// Write-protect stays on except while writing.
static void unprotect() { rtc.SetIsWriteProtected(false); }
static void protect() { rtc.SetIsWriteProtected(true); }

bool rtcBegin()
{
	rtc.Begin();
	// The CR1220 is not rechargeable: make sure the trickle charger is off.
	bool fix = rtc.GetTrickleChargeSettings() != DS1302Tcr_Disabled;
	bool halted = !rtc.GetIsRunning();
	unprotect();
	if (fix) rtc.SetTrickleChargeSettings(DS1302Tcr_Disabled);
	if (halted) rtc.SetIsRunning(true);
	protect();
	time_t t;
	bool ok = rtcRead(t);
	Serial.printf("rtc:%s%s %s\n", fix ? " trickle disabled" : "", halted ? " started" : "",
		ok ? "ok" : "no valid time");
	return ok;
}

bool rtcRead(time_t &utc)
{
	RtcDateTime t = rtc.GetDateTime();  // garbage if the DS1302 doesn't answer
	if (!t.IsValid()) return false;
	utc = t.Unix32Time();
	return utc >= MIN_VALID_TIME;
}

void rtcWrite(time_t utc)
{
	RtcDateTime t;
	t.InitWithUnix32Time(utc);
	unprotect();
	rtc.SetDateTime(t);
	protect();
}
