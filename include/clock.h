// Time of day. The system clock is the reference; the DS1302 restores it after
// a power cut and NTP keeps both right while WiFi is up.
#pragma once
#include <Arduino.h>
#include <time.h>

void clockBegin();                       // system time from the DS1302, if it has one
void clockConfigure();                   // apply netcfg.tz / netcfg.ntp, (re)start NTP
void clockLoop();                        // call often: hands new time to the DS1302
bool clockNow(struct tm &local);         // false while the time is unknown
void clockSetLocal(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute);
void clockAdjust(int32_t seconds);       // drift correction
bool clockNtpFresh();                    // NTP answered within NTP_FRESH_S
uint32_t clockNtpAge();                  // seconds since the last NTP answer, UINT32_MAX if never
