// Time of day. The system clock is the reference; the DS1302 restores it after
// a power cut and NTP (or, where NTP is blocked, HTTP) keeps both right while WiFi is up.
#pragma once
#include <Arduino.h>
#include <time.h>

void clockBegin();                       // system time from the DS1302, if it has one
void clockConfigure();                   // apply netcfg.tz / netcfg.ntp, (re)start NTP; call on WiFi connect
void clockOffline();                     // call on WiFi disconnect: forget the DHCP NTP server
bool clockDhcpNtp(char *buf, size_t size);  // the NTP server DHCP announced, if any
bool clockNtpServer(uint8_t i, char *buf, size_t size);  // NTP slot i (0..2): name or address, false if empty
void clockLoop();                        // call often: hands new time to the DS1302
bool clockNow(struct tm &local);         // false while the time is unknown
void clockSetLocal(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute);
void clockAdjust(int32_t seconds);       // drift correction
void clockOffer(time_t utc, uint32_t atMs);  // HTTP Date, any task: utc's second was running at millis() atMs
bool clockSyncFresh();                   // NTP or HTTP set the time within SYNC_FRESH_S
uint32_t clockSyncAge();                 // seconds since NTP or HTTP set the time, UINT32_MAX if never
const char *clockSyncSource();           // "NTP" or "HTTP"
uint32_t clockNtpAge();                  // seconds since the last NTP answer, UINT32_MAX if never
