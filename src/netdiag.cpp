#include "netdiag.h"
#include <WiFi.h>
#include <lwip/sockets.h>
#include "clock.h"
#include "config.h"

static TaskHandle_t task;
static char servers[3][64];  // copied from the SNTP slots before each run

// A name is looked up; an address is used as it is.
static bool resolve(const char *host, IPAddress &ip)
{
	if (ip.fromString(host)) return true;
	uint32_t t = millis();
	if (!WiFi.hostByName(host, ip) || ip == IPAddress()) {
		Serial.printf("diag:   %s: DNS lookup failed after %lu ms\n", host, millis() - t);
		return false;
	}
	Serial.printf("diag:   %s is %s (DNS %lu ms)\n", host, ip.toString().c_str(), millis() - t);
	return true;
}

static void probeNtp(const char *host)
{
	IPAddress ip;
	if (!resolve(host, ip)) return;
	int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s < 0) {
		Serial.println("diag:   NTP: no socket");
		return;
	}
	struct timeval tv = {NET_DIAG_TIMEOUT_MS / 1000, (NET_DIAG_TIMEOUT_MS % 1000) * 1000};
	setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	struct sockaddr_in a = {};
	a.sin_family = AF_INET;
	a.sin_port = htons(123);
	a.sin_addr.s_addr = (uint32_t)ip;
	uint8_t p[48] = {0x1b};  // version 3, client
	uint32_t t = millis();
	int n = sendto(s, p, sizeof(p), 0, (struct sockaddr *)&a, sizeof(a)) == sizeof(p) ? recv(s, p, sizeof(p), 0) : -1;
	close(s);
	if (n < 48)
		Serial.printf("diag:   NTP %s: no answer in %lu ms\n", ip.toString().c_str(), millis() - t);
	else if (p[1] == 0)
		Serial.printf("diag:   NTP %s: refused (kiss code %.4s)\n", ip.toString().c_str(), (const char *)p + 12);
	else
		Serial.printf("diag:   NTP %s: answered in %lu ms, stratum %u\n", ip.toString().c_str(), millis() - t, p[1]);
}

static void probeHttp(const char *host)
{
	IPAddress ip;
	if (!resolve(host, ip)) return;
	WiFiClient c;
	uint32_t t = millis();
	if (!c.connect(ip, 80, NET_DIAG_TIMEOUT_MS)) {
		Serial.printf("diag:   HTTP %s:80: no connection after %lu ms\n", ip.toString().c_str(), millis() - t);
		return;
	}
	uint32_t connectMs = millis() - t;
	c.printf("HEAD / HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", host);
	t = millis();
	while (!c.available() && c.connected() && millis() - t < NET_DIAG_TIMEOUT_MS) delay(20);
	if (!c.available()) {
		Serial.printf("diag:   HTTP %s:80: connected in %lu ms, then %s after %lu ms\n", ip.toString().c_str(), connectMs,
			c.connected() ? "no reply" : "closed with no reply", millis() - t);
	} else {
		String line = c.readStringUntil('\n');
		line.trim();
		Serial.printf("diag:   HTTP %s:80: connected in %lu ms, \"%s\" after %lu ms\n", ip.toString().c_str(), connectMs,
			line.c_str(), millis() - t);
	}
	c.stop();
}

static void diagTask(void *)
{
	for (;;) {
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		Serial.printf("diag: IP %s, gateway %s, DNS %s %s, channel %d, %d dBm\n", WiFi.localIP().toString().c_str(),
			WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP(0).toString().c_str(), WiFi.dnsIP(1).toString().c_str(),
			WiFi.channel(), WiFi.RSSI());
		for (auto &s : servers)
			if (s[0] && WiFi.isConnected()) probeNtp(s);
		if (WiFi.isConnected()) probeHttp(NET_DIAG_HOST);
		Serial.println("diag: done");
	}
}

void netdiagBegin()
{
	if (NET_DIAG) xTaskCreate(diagTask, "netdiag", 6144, nullptr, 1, &task);
}

void netdiagLoop()
{
	if (!NET_DIAG) return;
	static uint32_t upSince, lastRun;
	static bool wasUp, ran;
	bool up = WiFi.isConnected();
	if (up && !wasUp) {
		upSince = millis();
		ran = false;
	}
	wasUp = up;
	if (!up || millis() - upSince < NET_DIAG_WAIT_MS) return;
	if (ran && (clockNtpAge() <= NTP_STALE_S || millis() - lastRun < NET_DIAG_PERIOD_MS)) return;
	ran = true;
	lastRun = millis();
	for (uint8_t i = 0; i < 3; i++)
		if (!clockNtpServer(i, servers[i], sizeof(servers[i]))) servers[i][0] = 0;
	xTaskNotifyGive(task);
}
