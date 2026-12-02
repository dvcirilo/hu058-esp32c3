#include "net.h"
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include "climate.h"
#include "clock.h"
#include "config.h"
#include "settings.h"
#include "thingspeak.h"
#include "ui.h"

// Nothing listens on the station (school/home network) side: the web server and
// the captive DNS are bound to the AP address and only run while the AP is up.
static const IPAddress AP_IP(192, 168, 4, 1);
static WebServer server(AP_IP, 80);
static WiFiUDP dnsUdp;
static bool portal, joining;     // setup AP up; new network saved from it, waiting to connect
static uint32_t portalActivity, onlineSince, downSince;

// ---- small helpers ----

static String apName()
{
	uint8_t mac[6];
	WiFi.macAddress(mac);
	char buf[24];
	snprintf(buf, sizeof(buf), "%s%02X%02X", AP_PREFIX, mac[4], mac[5]);
	return buf;
}

static String esc(const char *s)  // for HTML text and attribute values
{
	String o;
	for (; *s; s++) {
		switch (*s) {
		case '&': o += "&amp;"; break;
		case '<': o += "&lt;"; break;
		case '>': o += "&gt;"; break;
		case '"': o += "&quot;"; break;
		case '\'': o += "&#39;"; break;
		default: o += *s;
		}
	}
	return o;
}

static String jsonStr(const String &s)
{
	String o = "\"";
	for (char c : s) {
		if (c == '"' || c == '\\') o += '\\';
		if ((uint8_t)c >= 0x20) o += c;
	}
	return o + "\"";
}

static long argInt(const char *name, long lo, long hi, long fallback)
{
	if (!server.hasArg(name)) return fallback;
	return constrain(server.arg(name).toInt(), lo, hi);
}

static void argStr(const char *name, char *dst, size_t size)
{
	if (server.hasArg(name)) strlcpy(dst, server.arg(name).c_str(), size);
}

static void startWifi()
{
	if (!netcfg.ssid[0]) return;
	WiFi.begin(netcfg.ssid, netcfg.pass);
	downSince = millis();
	Serial.printf("wifi: connecting to %s as %s\n", netcfg.ssid, WiFi.macAddress().c_str());
}

// Station events on serial, to tell a network that never answers from one that rejects
// the password or the MAC, or one that lets the clock in but never hands out an address.
static void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info)
{
	static const char *const AUTH[] = {"open", "WEP", "WPA", "WPA2", "WPA/WPA2", "WPA2-Enterprise", "WPA3",
		"WPA2/WPA3", "WAPI", "OWE"};
	static uint8_t lastReason;
	static uint32_t lastLog;
	if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
		const auto &c = info.wifi_sta_connected;
		const uint8_t *b = c.bssid;
		Serial.printf("wifi: associated with %02X:%02X:%02X:%02X:%02X:%02X, channel %u, %s, %d dBm; waiting for DHCP\n",
			b[0], b[1], b[2], b[3], b[4], b[5], c.channel,
			c.authmode < sizeof(AUTH) / sizeof(*AUTH) ? AUTH[c.authmode] : "?", WiFi.RSSI());
		lastReason = 0;
	} else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
		// Auto-reconnect repeats this every few seconds: print a reason once, then every 30 s.
		uint8_t r = info.wifi_sta_disconnected.reason;
		if (r == lastReason && millis() - lastLog < 30000) return;
		lastReason = r;
		lastLog = millis();
		Serial.printf("wifi: not connected, reason %u %s\n", r, WiFi.disconnectReasonName((wifi_err_reason_t)r));
	}
}

// Captive DNS: every A query gets the AP address, anything else an empty answer.
static void dnsLoop()
{
	uint8_t b[512];
	int n = dnsUdp.parsePacket();
	if (n <= 0) return;
	if (n > (int)sizeof(b)) {
		dnsUdp.flush();
		return;
	}
	dnsUdp.read(b, n);
	if (n < 12 || (b[2] & 0x80) || b[4] != 0 || b[5] != 1) return;  // only single-question queries
	int i = 12;
	while (i < n && b[i]) i += b[i] + 1;  // question name
	i += 5;                               // terminating zero, type, class
	if (i > n) return;
	bool typeA = b[i - 4] == 0 && b[i - 3] == 1;
	b[2] = 0x84 | (b[2] & 0x01);  // response, authoritative, keep "recursion desired"
	b[3] = 0;                     // no error
	b[6] = 0;
	b[7] = typeA;                 // answers
	b[8] = b[9] = b[10] = b[11] = 0;
	const uint8_t ans[16] = {0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, AP_IP[0], AP_IP[1], AP_IP[2], AP_IP[3]};
	dnsUdp.beginPacket(dnsUdp.remoteIP(), dnsUdp.remotePort());
	dnsUdp.write(b, i);  // header and question; extra records (EDNS) dropped
	if (typeA) dnsUdp.write(ans, sizeof(ans));
	dnsUdp.endPacket();
}

// Belt and braces on top of the bound socket: only clients of the AP get an answer.
static bool fromAp()
{
	if (portal && server.client().localIP() == AP_IP) return true;
	server.send(403, "text/plain", "forbidden");
	return false;
}

// ---- status texts, shared by the page and status.json ----

static String fmtTemp(int16_t x10)  // in the display unit
{
	float v = x10 / 10.0f;
	if (settings.fahrenheit) v = v * 9 / 5 + 32;
	return String(v, 1) + (settings.fahrenheit ? " &deg;F" : " &deg;C");
}

static String timeText()
{
	struct tm t;
	if (!clockNow(t)) return "not set";
	char buf[32];
	strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %Z", &t);
	return buf;
}

static String tempText() { return climate.aht ? fmtTemp(roomTempX10(climate.tempX10)) : "no sensor"; }
static String rhText() { return climate.aht ? String(roomRhX10(climate.tempX10, climate.rhX10) / 10.0f, 1) + " %" : "no sensor"; }

static String presText()
{
	if (!climate.bmp) return "no sensor";
	String s = String(seaLevelHpa(climate.pascal), 1) + " hPa";
	if (netcfg.altitude) s += " (station " + String(climate.pascal / 100.0f, 1) + ")";
	return s;
}

static String wifiText()
{
	if (WiFi.isConnected())
		return esc(WiFi.SSID().c_str()) + ", " + WiFi.localIP().toString() + ", " + String(WiFi.RSSI()) + " dBm";
	return netcfg.ssid[0] ? "connecting to " + esc(netcfg.ssid) : "not configured";
}

static String ageText(uint32_t age)
{
	return age < 120 ? String(age) + " s ago" : String(age / 60) + " min ago";
}

static String ntpText()
{
	uint32_t age = clockSyncAge();
	if (age == UINT32_MAX) return "no answer yet";
	String t = String(clockSyncSource()) + ", " + ageText(age);
	if (strcmp(clockSyncSource(), "NTP")) {
		uint32_t ntp = clockNtpAge();
		t += ntp == UINT32_MAX ? " (NTP never answered)" : " (NTP " + ageText(ntp) + ")";
	}
	char ip[16];
	if (clockDhcpNtp(ip, sizeof(ip))) t += ", DHCP NTP server " + String(ip);
	return t;
}

static String tsText()
{
	char buf[64];
	tsStatus(buf, sizeof(buf));
	return esc(buf);
}

// ---- the page ----

static void addSelect(String &h, const char *name, const char *const *labels, uint8_t n, int current, int first = 0)
{
	h += "<select name=\"";
	h += name;
	h += "\">";
	for (uint8_t i = 0; i < n; i++) {
		h += "<option value=\"" + String(first + i) + "\"";
		if (first + i == current) h += " selected";
		h += ">";
		h += labels[i];
		h += "</option>";
	}
	h += "</select>";
}

static void addHourSelect(String &h, const char *name, int current)
{
	static const char *const H[24] = {"00", "01", "02", "03", "04", "05", "06", "07", "08", "09", "10", "11",
		"12", "13", "14", "15", "16", "17", "18", "19", "20", "21", "22", "23"};
	addSelect(h, name, H, 24, current);
}

static void row(String &h, const char *label)
{
	h += "<label><span>";
	h += label;
	h += "</span>";
}

static const char STYLE[] = R"(<style>
body{font-family:system-ui,sans-serif;margin:0 auto;max-width:34rem;padding:0 16px 2rem;background:#f4f4f4;color:#222}
h1{font-size:1.4rem}fieldset{background:#fff;border:1px solid #ccc;border-radius:6px;margin:0 0 1rem;padding:.6rem .9rem}
legend{font-weight:600;padding:0 .3rem}label{display:flex;align-items:center;gap:.6rem;margin:.35rem 0}
label span{flex:0 0 9.5rem}input,select{flex:1;min-width:0;font:inherit;padding:.3rem}
button{font:inherit;padding:.5rem 1.4rem}table{border-collapse:collapse;width:100%}td{padding:.2rem 0}
td:first-child{width:9.5rem;color:#555}.note{color:#666;font-size:.85rem;margin:.2rem 0}
.msg{background:#dfd;border:1px solid #9c9;padding:.5rem;border-radius:6px}
button.small{padding:.3rem .9rem}.net{display:block;width:100%;text-align:left;margin:.25rem 0;padding:.4rem .6rem}
@media(prefers-color-scheme:dark){body{background:#181818;color:#ddd}fieldset{background:#232323;border-color:#444}
td:first-child,.note{color:#999}input,select{background:#2c2c2c;color:#ddd;border:1px solid #555}.msg{background:#243824;border-color:#476}}
</style>)";

static const char SCRIPT[] = R"(<script>
function nets(wait,tries){fetch('/scan.json'+(wait&&!tries?'?start=1':'')).then(r=>r.json()).then(j=>{
const d=document.getElementById('nets');d.textContent='';
if(j.running){d.textContent='Looking...';setTimeout(()=>nets(1,1),1000);return}
j.nets.sort((a,b)=>b[1]-a[1]);
if(!j.nets.length&&wait)d.textContent='No networks found, try again.';
for(const n of j.nets){const b=document.createElement('button');b.type='button';b.className='net';
b.textContent=n[0]+'  ('+n[1]+' dBm'+(n[2]?', open':'')+')';
b.onclick=()=>{document.querySelector('[name=ssid]').value=n[0];document.querySelector('[name=pass]').focus()};d.appendChild(b)}
}).catch(()=>{if(wait&&tries<20)setTimeout(()=>nets(1,tries+1),1500)})}
document.getElementById('scan').onclick=()=>nets(1,0);nets(0,0);
setInterval(()=>fetch('/status.json').then(r=>r.json()).then(j=>{for(const k in j){const e=document.getElementById(k);if(e)e.innerHTML=j[k]}}).catch(()=>{}),5000);
</script>)";

static const char *const TZ_PRESETS[][2] = {
	{"UTC", "UTC0"},
	{"Brazil, Brasilia (UTC-3)", "<-03>3"},
	{"Brazil, Noronha (UTC-2)", "<-02>2"},
	{"Brazil, Manaus (UTC-4)", "<-04>4"},
	{"Brazil, Acre (UTC-5)", "<-05>5"},
	{"US Eastern", "EST5EDT,M3.2.0,M11.1.0"},
	{"US Central", "CST6CDT,M3.2.0,M11.1.0"},
	{"US Mountain", "MST7MDT,M3.2.0,M11.1.0"},
	{"US Pacific", "PST8PDT,M3.2.0,M11.1.0"},
	{"UK", "GMT0BST,M3.5.0/1,M10.5.0"},
	{"Portugal", "WET0WEST,M3.5.0/1,M10.5.0"},
	{"Central Europe", "CET-1CEST,M3.5.0,M10.5.0/3"},
	{"Eastern Europe", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
	{"Moscow", "MSK-3"},
	{"India", "IST-5:30"},
	{"China", "CST-8"},
	{"Japan", "JST-9"},
	{"Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
	{"New Zealand", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
};

static void addRecords(String &h)
{
	static const char *const NAMES[NUM_RECORDS] = {"Lowest temp.", "Highest temp.", "Lowest humidity", "Highest humidity"};
	h += "<table>";
	for (uint8_t i = 0; i < NUM_RECORDS; i++) {
		const Record &r = settings.minmax[i];
		h += "<tr><td>";
		h += NAMES[i];
		h += "</td><td>";
		if (r.ts[0] == 0) {
			h += "&mdash;";
		} else {
			h += i <= REC_TEMP_MAX ? fmtTemp(r.value * 5) : String(r.value) + " %";
			uint8_t month, day, hour, minute;
			recordTime(r, month, day, hour, minute);
			char buf[24];
			snprintf(buf, sizeof(buf), ", %02u-%02u %02u:%02u", settings.dayFirst ? day : month,
				settings.dayFirst ? month : day, hour, minute);
			h += buf;
		}
		h += "</td></tr>";
	}
	h += "</table>";
}

static void handleRoot()
{
	if (!fromAp()) return;
	portalActivity = millis();
	const Settings &s = settings;
	String h;
	h.reserve(12000);
	h += "<!doctype html><html><head><meta charset=utf-8><meta name=viewport content=\"width=device-width,initial-scale=1\">"
	     "<title>HU-058 clock</title>";
	h += STYLE;
	h += "</head><body><h1>HU-058 clock</h1>";
	if (server.hasArg("saved"))
		h += "<p class=msg>Saved." + String(joining ? " Connecting to the new network: watch the WiFi line below. "
		                                              "The access point closes a minute after it connects." : "") + "</p>";
	if (server.hasArg("badpass")) h += "<p class=msg>AP password not changed: it needs 8 to 63 characters.</p>";

	h += "<fieldset><legend>Now</legend><table>";
	h += "<tr><td>Time</td><td id=time>" + timeText() + "</td></tr>";
	h += "<tr><td>Temperature</td><td id=temp>" + tempText() + "</td></tr>";
	h += "<tr><td>Humidity</td><td id=rh>" + rhText() + "</td></tr>";
	h += "<tr><td>Pressure</td><td id=pres>" + presText() + "</td></tr>";
	h += "<tr><td>WiFi</td><td id=wifi>" + wifiText() + "</td></tr>";
	h += "<tr><td>MAC</td><td>" + WiFi.macAddress() + "</td></tr>";  // station MAC, as the router sees it
	h += "<tr><td>Time sync</td><td id=ntp>" + ntpText() + "</td></tr>";
	h += "<tr><td>ThingSpeak</td><td id=ts>" + tsText() + "</td></tr>";
	h += "</table></fieldset>";

	h += "<form method=post action=/save>";

	h += "<fieldset><legend>Display</legend>";
	static const char *const DP[6] = {"time", "time, temp.", "time, temp., humidity", "time, date",
		"time, temp., date", "time, temp., humidity, date"};
	static const char *const COLORS[12] = {"red", "green", "blue", "yellow", "cyan", "magenta", "white",
		"orange", "purple", "pink", "lime", "azure"};
	static const char *const BR[10] = {"auto", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
	static const char *const H12[2] = {"24 hour", "12 hour"};
	static const char *const DF[2] = {"MM-DD", "DD-MM"};
	static const char *const UNIT[2] = {"&deg;C", "&deg;F"};
	row(h, "Screens"); addSelect(h, "dp", DP, 6, s.displayMode); h += "</label>";
	row(h, "Colour"); addSelect(h, "color", COLORS, 12, s.color); h += "</label>";
	row(h, "Brightness"); addSelect(h, "br", BR, NUM_LEVELS + 1, s.brightness); h += "</label>";
	row(h, "Time format"); addSelect(h, "h12", H12, 2, s.hour12); h += "</label>";
	row(h, "Date order"); addSelect(h, "df", DF, 2, s.dayFirst); h += "</label>";
	row(h, "Unit"); addSelect(h, "unit", UNIT, 2, s.fahrenheit); h += "</label>";
	row(h, "Temp. offset &deg;C");
	h += "<input type=number name=cal step=0.1 min=-10 max=10 value=\"" + String(s.tempCal / 10.0f, 1) + "\"></label>";
	h += "</fieldset>";

	h += "<fieldset><legend>Alarm and chime</legend>";
	static const char *const AL[3] = {"off", "every day", "Monday to Friday"};
	static const char *const ONOFF[2] = {"off", "on"};
	char hm[6];
	snprintf(hm, sizeof(hm), "%02u:%02u", s.alarmHour, s.alarmMinute);
	row(h, "Alarm"); addSelect(h, "al", AL, 3, s.alarmMode); h += "</label>";
	row(h, "Alarm time"); h += "<input type=time name=alt value=\"" + String(hm) + "\"></label>";
	row(h, "Hourly chime"); addSelect(h, "ch", ONOFF, 2, s.chime); h += "</label>";
	row(h, "Chime from"); addHourSelect(h, "chf", s.chimeFrom); h += "</label>";
	row(h, "Chime to"); addHourSelect(h, "cht", s.chimeTo); h += "</label>";
	h += "</fieldset>";

	h += "<fieldset><legend>Time</legend>";
	row(h, "Time zone");
	h += "<select onchange=\"if(this.value)this.form.tz.value=this.value\"><option value=\"\">choose&hellip;</option>";
	for (auto &p : TZ_PRESETS) {
		h += "<option value=\"" + esc(p[1]) + "\"";
		if (!strcmp(p[1], netcfg.tz)) h += " selected";
		h += ">" + String(p[0]) + "</option>";
	}
	h += "</select></label>";
	row(h, "POSIX TZ"); h += "<input name=tz maxlength=64 value=\"" + esc(netcfg.tz) + "\"></label>";
	row(h, "NTP server"); h += "<input name=ntp maxlength=64 value=\"" + esc(netcfg.ntp) + "\"></label>";
	row(h, "Drift s/day");
	h += "<input type=number name=drift min=-58 max=58 value=\"" + String(s.drift) + "\"></label>";
	h += "<p class=note>Drift correction is applied at 03:30:30, only while NTP is out of reach.</p>";
	h += "</fieldset>";

	h += "<fieldset><legend>WiFi</legend>";
	row(h, "Network"); h += "<input name=ssid maxlength=32 value=\"" + esc(netcfg.ssid) + "\"></label>";
	h += "<p><button type=button id=scan class=small>Look for networks</button></p><div id=nets class=note></div>";
	row(h, "Password");
	h += "<input type=password name=pass maxlength=64 placeholder=\"" +
	     String(netcfg.ssid[0] ? "unchanged" : "") + "\"></label>";
	h += "<p class=note>Leave the password empty to keep it, unless you change the network.</p>";
	h += "</fieldset>";

	h += "<fieldset><legend>Setup access point</legend>";
	row(h, "AP password");
	h += "<input type=password name=appass maxlength=63 placeholder=\"" +
	     String(netcfg.apPass[0] ? "unchanged" : "none (open)") + "\"></label>";
	h += "<label><span>Remove password</span><input type=checkbox name=apopen value=1 style=\"flex:0\"></label>";
	h += "<p class=note>This page is only reachable through the clock's own access point (" + esc(apName().c_str()) +
	     "), never from the network it joins. 8 to 63 characters; applies the next time the AP opens.</p>";
	h += "</fieldset>";

	h += "<fieldset><legend>ThingSpeak</legend>";
	row(h, "Write API key"); h += "<input name=tskey maxlength=23 value=\"" + esc(netcfg.tsKey) + "\"></label>";
	row(h, "Every (minutes)");
	h += "<input type=number name=tsmin min=0 max=1440 value=\"" + String(netcfg.tsMinutes) + "\"></label>";
	row(h, "Altitude (m)");
	h += "<input type=number name=altm min=-500 max=9000 value=\"" + String(netcfg.altitude) + "\"></label>";
	h += "<p class=note>field1 temperature &deg;C, field2 humidity %, field3 sea-level pressure hPa, "
	     "field4 BMP280 temperature &deg;C, field5 WiFi signal dBm, field6 minutes since NTP answered. "
	     "Averages over the period. 0 minutes turns uploads off.</p>";
	h += "</fieldset>";

	h += "<button>Save</button></form><p></p>";

	h += "<fieldset><legend>Min / max</legend>";
	addRecords(h);
	h += "<form method=post action=/clear onsubmit=\"return confirm('Clear the records?')\">"
	     "<p><button>Clear</button></p></form></fieldset>";

	h += SCRIPT;
	h += "</body></html>";

	server.send(200, "text/html", h);
}

static void handleSave()
{
	if (!fromAp()) return;
	portalActivity = millis();
	Settings &s = settings;
	s.displayMode = argInt("dp", 0, 5, s.displayMode);
	s.color = argInt("color", 0, NUM_COLORS - 1, s.color);
	s.brightness = argInt("br", 0, NUM_LEVELS, s.brightness);
	s.hour12 = argInt("h12", 0, 1, s.hour12);
	s.dayFirst = argInt("df", 0, 1, s.dayFirst);
	s.fahrenheit = argInt("unit", 0, 1, s.fahrenheit);
	if (server.hasArg("cal")) s.tempCal = constrain(lroundf(server.arg("cal").toFloat() * 10), -100, 100);
	s.alarmMode = argInt("al", 0, 2, s.alarmMode);
	if (server.hasArg("alt")) {
		int h, m;
		if (sscanf(server.arg("alt").c_str(), "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60)
			s.alarmHour = h, s.alarmMinute = m;
	}
	s.chime = argInt("ch", 0, 1, s.chime);
	s.chimeFrom = argInt("chf", 0, 23, s.chimeFrom);
	s.chimeTo = argInt("cht", 0, 23, s.chimeTo);
	s.drift = argInt("drift", -58, 58, s.drift);
	settingsSave();

	NetConfig old = netcfg;
	argStr("tz", netcfg.tz, sizeof(netcfg.tz));
	argStr("ntp", netcfg.ntp, sizeof(netcfg.ntp));
	argStr("ssid", netcfg.ssid, sizeof(netcfg.ssid));
	// Empty password: keep the old one, unless the network changed (then it's an open network).
	if (server.hasArg("pass") && (server.arg("pass").length() || strcmp(old.ssid, netcfg.ssid)))
		argStr("pass", netcfg.pass, sizeof(netcfg.pass));
	bool badPass = false;
	if (server.hasArg("apopen")) {
		netcfg.apPass[0] = 0;
	} else if (server.arg("appass").length()) {
		if (server.arg("appass").length() >= 8) argStr("appass", netcfg.apPass, sizeof(netcfg.apPass));
		else badPass = true;
	}
	argStr("tskey", netcfg.tsKey, sizeof(netcfg.tsKey));
	netcfg.tsMinutes = argInt("tsmin", 0, 1440, netcfg.tsMinutes);
	netcfg.altitude = argInt("altm", -500, 9000, netcfg.altitude);
	if (memcmp(&old, &netcfg, sizeof(netcfg))) netConfigSave();

	if (strcmp(old.tz, netcfg.tz) || strcmp(old.ntp, netcfg.ntp)) clockConfigure();
	if (strcmp(old.ssid, netcfg.ssid) || strcmp(old.pass, netcfg.pass)) {
		WiFi.disconnect();
		if (portal) joining = true;
		startWifi();
	}
	server.sendHeader("Location", badPass ? "/?saved=1&badpass=1" : "/?saved=1");
	server.send(303);
}

static void handleClear()
{
	if (!fromAp()) return;
	portalActivity = millis();
	uiClearRecords();
	server.sendHeader("Location", "/");
	server.send(303);
}

static void handleStatus()
{
	if (!fromAp()) return;
	portalActivity = millis();
	String j = "{\"time\":" + jsonStr(timeText()) + ",\"temp\":" + jsonStr(tempText()) + ",\"rh\":" + jsonStr(rhText()) +
	           ",\"pres\":" + jsonStr(presText()) + ",\"wifi\":" + jsonStr(wifiText()) + ",\"ntp\":" + jsonStr(ntpText()) +
	           ",\"ts\":" + jsonStr(tsText()) + "}";
	server.send(200, "application/json", j);
}

// Networks seen by the last scan, strongest first, one entry per name: [[ssid, dBm, open], ...].
// ?start=1 starts a new scan; the page polls until "running" is false.
static void handleScan()
{
	if (!fromAp()) return;
	portalActivity = millis();
	int n = WiFi.scanComplete();
	if (server.hasArg("start") && n != WIFI_SCAN_RUNNING) {
		WiFi.scanDelete();
		n = WiFi.scanNetworks(true);
	}
	String j = String("{\"running\":") + (n == WIFI_SCAN_RUNNING ? "true" : "false") + ",\"nets\":[";
	bool first = true;
	for (int i = 0; i < n; i++) {
		String ssid = WiFi.SSID(i);
		if (!ssid.length()) continue;  // hidden
		bool best = true;  // keep the strongest of each name
		for (int k = 0; k < n && best; k++)
			if (k != i && WiFi.SSID(k) == ssid && (WiFi.RSSI(k) > WiFi.RSSI(i) || (WiFi.RSSI(k) == WiFi.RSSI(i) && k < i)))
				best = false;
		if (!best) continue;
		if (!first) j += ',';
		first = false;
		j += "[" + jsonStr(ssid) + "," + String(WiFi.RSSI(i)) + "," + (WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "1" : "0") + "]";
	}
	j += "]}";
	server.send(200, "application/json", j);
}

// Phones probe a known URL to detect a captive portal: send every foreign host to the page.
static void handleNotFound()
{
	if (!fromAp()) return;
	if (server.hostHeader() != AP_IP.toString()) {
		portalActivity = millis();
		server.sendHeader("Location", "http://" + AP_IP.toString() + "/");
		server.send(302);
		return;
	}
	server.send(404, "text/plain", "not found");
}

// ---- public ----

void netBegin()
{
	WiFi.persistent(false);  // credentials live in our own NVS record
	WiFi.mode(WIFI_STA);
	WiFi.setTxPower((wifi_power_t)WIFI_TX_QDBM);
	WiFi.setAutoReconnect(true);
	WiFi.onEvent(onWifiEvent);

	server.on("/", HTTP_GET, handleRoot);
	server.on("/save", HTTP_POST, handleSave);
	server.on("/clear", HTTP_POST, handleClear);
	server.on("/status.json", HTTP_GET, handleStatus);
	server.on("/scan.json", HTTP_GET, handleScan);
	server.onNotFound(handleNotFound);

	clockConfigure();
	if (netcfg.ssid[0]) startWifi();
	else netStartPortal();
}

void netStartPortal()
{
	if (portal) return;
	portal = true;
	joining = false;
	portalActivity = millis();
	if (!WiFi.isConnected()) {
		// STA connection attempts hop channels and knock phones off the AP.
		WiFi.setAutoReconnect(false);
		WiFi.disconnect();
	}
	WiFi.mode(WIFI_AP_STA);
	WiFi.setTxPower((wifi_power_t)WIFI_TX_QDBM);
	WiFi.softAPConfig(AP_IP, AP_IP, IPAddress(255, 255, 255, 0));
	WiFi.softAP(apName().c_str(), netcfg.apPass[0] ? netcfg.apPass : nullptr);
	server.begin();
	dnsUdp.begin(AP_IP, 53);
	WiFi.scanNetworks(true);
	Serial.printf("wifi: setup AP %s%s, http://%s/\n", apName().c_str(), netcfg.apPass[0] ? " (password)" : " (open)",
		AP_IP.toString().c_str());
	uiShowMessage("APon");
}

void netStopPortal()
{
	if (!portal) return;
	portal = joining = false;
	server.stop();
	dnsUdp.stop();
	WiFi.softAPdisconnect(true);
	WiFi.mode(WIFI_STA);
	WiFi.setAutoReconnect(true);
	if (!WiFi.isConnected()) startWifi();
	Serial.println("wifi: setup AP closed");
	uiShowMessage("AP--");
}

bool netPortalActive()
{
	return portal;
}

bool netConnected()
{
	return WiFi.isConnected();
}

void netLoop()
{
	if (portal) {
		dnsLoop();
		server.handleClient();
	}

	bool up = WiFi.isConnected();
	static bool wasUp;
	if (up && !wasUp) {
		onlineSince = millis();
		clockConfigure();  // restart SNTP: sync now rather than at its next retry
		Serial.printf("wifi: connected, %s\n", WiFi.localIP().toString().c_str());
	}
	if (!up && wasUp) {
		downSince = millis();
		clockOffline();
		Serial.println("wifi: disconnected");
	}
	wasUp = up;

	if (portal) {
		if (joining && up && millis() - onlineSince > AP_LINGER_MS) netStopPortal();
		else if (millis() - portalActivity > AP_IDLE_MS) netStopPortal();
	} else if (!up && netcfg.ssid[0] && millis() - downSince > WIFI_RETRY_MS) {
		WiFi.disconnect();
		startWifi();
	}
}
