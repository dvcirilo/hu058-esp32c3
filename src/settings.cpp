#include "settings.h"
#include <Preferences.h>
#include "config.h"

// NVS namespace "hu058", one blob per struct. Bump the version when a struct changes.
static const char *const NS = "hu058";
static const uint8_t SETTINGS_VERSION = 1, NET_VERSION = 2;

Settings settings;
NetConfig netcfg;
static Settings saved;  // what's in flash, so unchanged saves cost nothing

static bool loadBlob(const char *key, uint8_t version, void *data, size_t size)
{
	Preferences p;
	p.begin(NS, true);
	bool ok = p.getUChar((String(key) + "v").c_str(), 0) == version && p.getBytesLength(key) == size &&
	          p.getBytes(key, data, size) == size;
	p.end();
	return ok;
}

static void saveBlob(const char *key, uint8_t version, const void *data, size_t size)
{
	Preferences p;
	p.begin(NS, false);
	p.putBytes(key, data, size);
	p.putUChar((String(key) + "v").c_str(), version);
	p.end();
}

void settingsReset()
{
	settings = DEFAULTS;
}

void settingsLoad()
{
	if (loadBlob("s", SETTINGS_VERSION, &settings, sizeof(settings))) {
		if (settings.brightness > NUM_LEVELS) settings.brightness = NUM_LEVELS;  // fewer levels than when saved
		saved = settings;
		Serial.println("settings: loaded");
	} else {
		settingsReset();
		settingsSave();
		Serial.println("settings: defaults");
	}
}

void settingsSave()
{
	if (!memcmp(&saved, &settings, sizeof(settings))) return;
	saveBlob("s", SETTINGS_VERSION, &settings, sizeof(settings));
	saved = settings;
}

void netConfigLoad()
{
	if (loadBlob("n", NET_VERSION, &netcfg, sizeof(netcfg))) {
		// Guard against anything unterminated.
		netcfg.ssid[sizeof(netcfg.ssid) - 1] = netcfg.pass[sizeof(netcfg.pass) - 1] = 0;
		netcfg.apPass[sizeof(netcfg.apPass) - 1] = netcfg.tz[sizeof(netcfg.tz) - 1] = 0;
		netcfg.ntp[sizeof(netcfg.ntp) - 1] = netcfg.tsKey[sizeof(netcfg.tsKey) - 1] = 0;
		return;
	}
	memset(&netcfg, 0, sizeof(netcfg));
	strlcpy(netcfg.apPass, AP_PASSWORD, sizeof(netcfg.apPass));
	strlcpy(netcfg.tz, DEFAULT_TZ, sizeof(netcfg.tz));
	strlcpy(netcfg.ntp, DEFAULT_NTP, sizeof(netcfg.ntp));
	netcfg.tsMinutes = DEFAULT_TS_MINUTES;
}

void netConfigSave()
{
	saveBlob("n", NET_VERSION, &netcfg, sizeof(netcfg));
}

void recordStamp(Record &r, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute)
{
	uint32_t v = ((uint32_t)month << 16) | ((uint32_t)day << 11) | ((uint16_t)hour << 6) | minute;
	r.ts[0] = v >> 16;
	r.ts[1] = v >> 8;
	r.ts[2] = v;
}

void recordTime(const Record &r, uint8_t &month, uint8_t &day, uint8_t &hour, uint8_t &minute)
{
	uint32_t v = ((uint32_t)r.ts[0] << 16) | ((uint16_t)r.ts[1] << 8) | r.ts[2];
	month = v >> 16;
	day = (v >> 11) & 0x1F;
	hour = (v >> 6) & 0x1F;
	minute = v & 0x3F;
}
