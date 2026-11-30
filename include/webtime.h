// Time from the Date header of an HTTP response, for networks that block NTP
// (UDP 123) but let HTTP through. ThingSpeak uploads bring one for free; when
// there are none, a HEAD request to HTTP_TIME_URL is made instead.
#pragma once
#include <Arduino.h>
#include <time.h>

void webtimeBegin();
void webtimeLoop();  // call often: asks for the time while NTP is failing
bool webtimeParse(const String &date, time_t &utc);  // "Sun, 30 Nov 2026 12:34:56 GMT"
