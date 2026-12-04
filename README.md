# HU-058 clock with ESP32-C3 Super Mini and AHT30

Firmware for the HU-058 RGB LED clock kit with an ESP32-C3 Super Mini in place of the
original 8051 microcontroller. It does everything the
[Arduino Pro Mini version](https://github.com/dvcirilo/hu058-pro-mini) does, with the same buttons and menu, and
adds WiFi:

- a setup access point with a captive portal and a settings page, reachable only through
  that access point: nothing listens on the network the clock joins
- time from NTP, or from HTTP on networks that block NTP, with time zone and daylight saving
- temperature, humidity and (with a BMP280) pressure uploaded to ThingSpeak

## Features

- Time, temperature, humidity and date in a configurable display cycle
- Auto-brightness from the board's light sensor, fading smoothly as the room changes, or 9 fixed levels
- Colour balance with 15 levels per channel, so white looks white
- One display colour out of 12
- 12/24h, MM-DD or DD-MM, °C or °F
- Temperature offset (humidity is corrected along with it)
- Alarm (every day or Monday to Friday) and hourly chime with a quiet-hours window
- Minimum and maximum temperature and humidity, with the date and time of each
- NTP time sync, with an HTTP fallback; the DS1302 and its battery keep the time through power cuts
- Daily drift correction, used only while neither NTP nor HTTP gives the time
- Settings page (setup AP only) for everything in the menu, plus WiFi, time zone and ThingSpeak
- ThingSpeak uploads: temperature, humidity, sea-level pressure, BMP280 temperature
- Settings and records kept in flash

## Hardware

- HU-058 clock kit (the version with the DS1302)
- ESP32-C3 Super Mini
- AHT30 temperature and humidity module, or an AHT20 + BMP280 module (the BMP280 is
  found automatically and adds pressure)
- 47K resistor for the light sensor, 4.7K for the DS1302, 4.7K for the buzzer (see
  below)

## Connections

The Super Mini connects to the 8051's socket (U4). The display, button and LDR pins are
the same as in [3ATIVE's ESPHome build](https://github.com/3ative/HU-058-WiFi-Clock).

| Socket pin | Signal | Super Mini |
|---|---|---|
| 1 | Display driver 2 CLK | GPIO6 |
| 2 | Display driver 2 DATA | GPIO7 |
| 4 | Light sensor (LDR) | GPIO1 |
| 5 | Display driver 1 DATA | GPIO5 |
| 6 | +5V | 5V |
| 8 | GND | GND |
| 9 | Bottom button (menu) | GPIO10 |
| 10 | Top button (adjust) | GPIO3 |
| 11 | Buzzer | GPIO2 |
| 12 | DS1302 SCLK | GPIO20 |
| 13 | DS1302 I/O | GPIO21, through 4.7K |
| 14 | DS1302 RST | GPIO0 |
| 16 | Display driver 1 CLK | GPIO4 |
| — | AHT30 VIN / GND | **3V3** / GND |
| — | AHT30 SDA / SCL | GPIO8 / GPIO9 |

Socket pins 3, 7 and 15 are not connected. All 13 usable GPIOs are taken.

### Changes for 3.3V

The ESP32-C3 runs at 3.3V and its pins are not 5V tolerant, while the clock board runs
at 5V. The display drivers take the 3.3V signals as they are (misterblack1 and 3ATIVE
both confirm this), but the rest needs these changes:

- **Light sensor**: R1 (10K) goes from pin 4 to +5V, which would put up to 5V on the ADC.
  Lift its +5V end and connect it to the Super Mini's 3V3 instead, and swap it for a 47K.
  The ADC only measures up to about 2.5V; with 10K it would saturate in a dim room. With
  47K it reaches the dark end of the brightness curve. If you keep 10K, set
  `LDR_PULLUP_OHM` in `include/config.h`.
- **DS1302 I/O**: the DS1302 drives this line to 5V when it answers. A 4.7K resistor in
  series limits the current into the C3's pin. The DS1302 reads 3.3V as high (its
  threshold is 2.0V), so CE and SCLK are wired directly.
- **Buzzer**: pin 11 goes through R5 (10K) to the base of a PNP whose emitter is at +5V,
  so a 3.3V high still turns it on. The firmware drives the pin open drain (low = on,
  floating = off). The floating pin still leaks a little base current through the C3's
  protection diode. Fix that with a **4.7K between Q1's base and emitter** (base to +5V).
- **Sensor supply**: power the AHT30 / AHT20 + BMP280 module from **3V3**, not 5V. The
  module's I2C pull-ups go to its supply, and that is what the C3 sees.

GPIO2, 8 and 9 are strapping pins and have to be high at reset. The buzzer circuit and
the I2C pull-ups take care of that. GPIO8 is also the Super Mini's blue LED, which
flickers with I2C traffic, and GPIO9 is its BOOT button.

### Power

The Super Mini's 5V pin is fed from the clock's +5V (socket pin 6), and the clock's USB
socket powers everything. When you plug USB into the Super Mini to flash it, it feeds the
clock's 5V rail too. Don't power both at the same time.

The AHT30 is mounted outside the enclosure, because the LED drivers heat up the inside
of the case.

## Usage

| Where | Bottom button | Top button |
|---|---|---|
| Normal display | open the menu | first press shows the brightness, next presses cycle Auto → 1 → … → 9 |
| Normal display, hold 2s | open / close the setup AP (`APon` / `AP--`) | min/max viewer |
| Menu | save, next item | +1 (hold to repeat) |
| Min/max viewer | exit; hold 2s to clear the records | next screen |
| Alarm ringing | stop | stop |
| Both together | factory reset (clock settings; WiFi setup stays) | |

### Menu

Same as the Pro Mini version. Items that don't apply are skipped. The menu closes after
the last item, or after 15s without a press. The field being edited flashes.

| Shows | Setting |
|---|---|
| `dP 2` | Screens in the cycle (see below) |
| `C  1` | Colour, shown in the colour itself |
| `br A` | Brightness: A (auto) or 1–9 |
| `24H` / `12H` | Time format. In 12H mode the AM mark lights before noon. |
| `12-31` / `31-12` | Date order, MM-DD or DD-MM |
| `°C` / `°F` | Temperature unit |
| ` 25°C` | Temperature offset: adjust until it reads right |
| `AL--` / `AL 7` / `AL 5` | Alarm off / every day / Monday to Friday |
| `07:00` | Alarm hour, minute |
| `Ch--` / `Chon` | Hourly chime off / on |
| `08÷22` | Chime from hour, to hour |
| `2026`, `11-28`, `14:05` | Year, month, day, hour, minute (local time) |
| `d 00` / `d-05` | Drift correction in seconds per day, applied at 03:30:30 |

Setting the time by hand works without WiFi. Once NTP (or HTTP) gives the time, it takes over.

### Screens

Every other screen shows for 2s, and the time for the rest of a cycle that divides the
minute, so each screen comes at the same seconds every minute:

| Screens after the time | Cycle | Time shows | Others start at |
|---|---|---|---|
| 1 | 12s | 10s | :10, :22, :34, :46, :58 |
| 2 | 20s | 16s | :16, :36, :56 |
| 3 | 20s | 14s | :14, :34, :54 |

| dP | Cycle |
|---|---|
| 0 | time |
| 1 | time, temperature |
| 2 | time, temperature, humidity |
| 3 | time, date |
| 4 | time, temperature, date |
| 5 | time, temperature, humidity, date |

While the alarm is on, the degree mark glows dimly on the time screen.

### Min/max

The clock keeps the lowest and highest temperature and humidity, with the date and time
of each, until they're cleared. The viewer shows `t Lo` → value → date → time, then
`t Hi`, `rHLo` and `rHHi`. The web page lists them too, and can clear them.

## WiFi setup

1. On first boot (no network saved) the clock opens an access point named
   `HU-058-XXXX` and shows `APon`. Later on, hold the bottom button for 2s to open it
   (and again to close it, `AP--`).
2. Join it from a phone. The settings page opens by itself (captive portal); if it
   doesn't, browse to `http://192.168.4.1/`.
3. Pick your network, enter the password and the time zone, and save. The WiFi line in
   the status box shows when the clock is connected. The box also shows the clock's MAC,
   for networks that only let registered devices in.
4. The access point closes a minute after the clock gets online, or after 10 minutes
   without a page load.

The page has everything in the menu (except setting the time by hand), plus:

| Setting | |
|---|---|
| Time zone | A preset, or any POSIX TZ string (e.g. `<-03>3`, `CET-1CEST,M3.5.0,M10.5.0/3`) |
| NTP server | Default `pool.ntp.org`; `time.google.com` and `time.cloudflare.com` are also asked, and a server the network announces over DHCP comes first |
| WiFi network, password | |
| AP password | Locks the setup AP (8–63 characters). Empty by default, so the first setup works. |
| ThingSpeak write API key | Empty turns uploads off |
| ThingSpeak period | Minutes, 0 turns uploads off. Default 5. |
| Altitude | Metres, for the sea-level pressure. 0 uploads station pressure. |

### Network exposure

The clock is meant to sit on a shared network (a school, say) without offering anything
on it:

- The web server and the captive DNS are bound to the AP address (192.168.4.1) and only
  run while the setup AP is open. On the network the clock joins it listens on no port.
- No mDNS or other announcements. The DHCP hostname is the ESP32's default.
- The only traffic it starts is NTP (UDP 123 to the configured server, two fallbacks,
  and the server the network announces over DHCP, if any), DNS lookups, the ThingSpeak upload (HTTP to `api.thingspeak.com`) if a key
  is set, and, only while NTP isn't answering, an HTTP HEAD request to
  `api.thingspeak.com` for the time. With `NET_DIAG` on, the network check also asks
  each NTP server and sends a HEAD request to `api.thingspeak.com` after connecting.
- The setup AP only opens on a button press, or by itself when no network is saved.

Anyone who can press the button can open the AP. Set an AP password so they still can't
change settings. The factory reset (both buttons) keeps the network setup, AP password
included; if you forget it, erase and reflash with `pio run -t erase -t upload`.

## ThingSpeak

Create a channel with eight fields and paste its Write API Key into the settings page.
Every period, the clock uploads the average of the readings it took (one every 10s):

| Field | Value |
|---|---|
| field1 | Temperature, °C, offset applied (as displayed) |
| field2 | Humidity, %RH, corrected for the offset (as displayed) |
| field3 | Pressure, hPa, reduced to sea level with the altitude setting (BMP280 only) |
| field4 | BMP280 temperature, °C, raw (BMP280 only) |
| field5 | WiFi signal, dBm |
| field6 | Minutes since NTP last answered (left out until it has): about 0 to 180 when NTP works, growing while it doesn't |
| field7 | LDR divider voltage, mV: lower is brighter |
| field8 | Uptime, hours: drops to 0 on every restart |

The first upload after a restart also sets the channel status to the reset reason
(`reset power-on`, `reset brownout`, `reset task-watchdog`, ...). Flashing over USB
restarts through the watchdog, so it should show `reset watchdog`.

Missing sensors leave their fields out. Fields 5 and 6 show how the clock's network is doing. Uploads run in the background over HTTP (so the
write key travels in clear text, which only lets someone add data to the channel), and
the result of the last one is shown on the settings page. Free ThingSpeak accounts accept
one update every 15s, so any period of 1 minute or more is fine.

## Time keeping

The ESP32's system clock keeps the time. At boot it's set from the DS1302, which holds
UTC. NTP sets the system clock when WiFi connects and every 3 hours after, and every
sync is copied to the DS1302. Time zone and daylight saving rules are applied for display
only.

If the network announces an NTP server over DHCP (option 42), the clock asks it first,
then the server from the settings page and `time.google.com`. Networks that block outside
NTP often run their own server and announce it this way. The settings page shows the
announced server; `NTP_FROM_DHCP` in `config.h` turns this off.

Some networks run their own server without announcing it: a school IoT network, for
example, may block outside NTP but answer from the same server its other networks
announce. Find it from a computer on one of those networks (`nmcli -f DHCP4 device show`
lists it as `ntp_servers`) and enter its address as the NTP server on the settings page.

Some networks (schools, often) block NTP but let HTTP through. If NTP hasn't answered in
4 hours, or since boot, the clock takes the time from the `Date` header of HTTP responses
instead: the ThingSpeak uploads carry one, and without uploads it sends a HEAD request to
`api.thingspeak.com` 30s after connecting, then every 3 hours (every 5 minutes while it
fails). That's good to about a second. The settings page shows which source set the time
last.

The drift setting nudges the clock once a day while neither NTP nor HTTP has set the
time in the last 24 hours. Note that between power cuts the ESP32's crystal keeps the time, not the
DS1302's, so a drift value tuned on the Pro Mini may need adjusting.

A DS1302 last set by the Pro Mini holds local time, so the first boot shows it shifted
by the UTC offset until NTP answers (or the time is set from the menu).

### Faults

- AHT30 not answering for a minute: temperature and humidity drop out of the display
  cycle. The sensor keeps being polled and comes back when reconnected. The BMP280 is
  handled the same way.
- No time from the DS1302 and none from NTP or HTTP yet: the display shows `rtc` and the alarm,
  chime and records wait. The clock works without a DS1302 when it has WiFi.
- WiFi down: the clock carries on offline and reconnects by itself. The serial output
  gives the reason a connection fails (e.g. `201 NO_AP_FOUND` for a network out of reach
  or on 5GHz only, `15 4WAY_HANDSHAKE_TIMEOUT` for a wrong password), and says when the
  clock got in but DHCP hasn't given it an address, as on networks where the MAC isn't
  registered yet.
- A network that needs a browser login (captive portal) or WPA2-Enterprise (802.1X) is
  not supported: it needs a plain WPA2/WPA3 password or an open network.

## Building

[PlatformIO](https://platformio.org/) project, environment `esp32c3`.

```sh
cp include/config.def.h include/config.h   # once, then edit config.h
pio run                                    # build
pio run -t upload                          # flash over the Super Mini's USB-C
pio device monitor                         # serial output, 115200 baud
```

If uploading fails, hold BOOT, tap RESET, release BOOT, and try again. After an upload
the board restarts through its watchdog: the default reset over USB can leave it in the
bootloader (display dark, buzzer on) until it's replugged.

The serial output shows the date, time, raw sensor values and light level every minute
(`STATUS_PRINT_S`), the min/max records at boot and whenever they change, and WiFi, NTP,
HTTP time and ThingSpeak events: the MAC it connects with, why a connection fails, the
NTP servers it asks and which one answered.

To find out what a network lets through, `NET_DIAG` in `config.h` runs a network check
10s after WiFi connects, and every 10 minutes while NTP isn't answering. It looks up and
asks each NTP server, then opens an HTTP connection to `api.thingspeak.com`, and prints
how far each step gets:

```
diag: IP 10.1.1.106, gateway 10.1.0.1, DNS 10.0.0.10 10.0.0.11, channel 1, -69 dBm
diag:   NTP 10.0.0.123: answered in 19 ms, stratum 2
diag:   time.google.com is 216.239.35.0 (DNS 43 ms)
diag:   NTP 216.239.35.0: no answer in 5001 ms
diag:   api.thingspeak.com is 54.225.243.156 (DNS 829 ms)
diag:   HTTP 54.225.243.156:80: connected in 165 ms, "HTTP/1.1 200 OK" after 1320 ms
diag: done
```

Set it to `false` once the network is known to work.

Libraries (fetched by PlatformIO): Makuna Rtc, OneButton. WiFi, the web server, HTTP
and NVS come with the ESP32 Arduino core.

All tunable values (factory defaults, colours and their balance, brightness levels, timings, buzzer,
auto-brightness curve, network defaults, WiFi transmit power) are in `include/config.h`;
the wiring is in `include/pins.h`. `config.h` is not in git, so local values such as a
default AP password stay private: before the first build, copy the template
`include/config.def.h` to `include/config.h` and edit the copy.

Many Super Minis have a poorly matched antenna and connect more reliably at reduced
transmit power, so it's set to 8.5dBm (`WIFI_TX_QDBM`). Raise it if the clock is far from
the router.

## Credits

- [misterblack1/HU-058_ESPHome](https://github.com/misterblack1/HU-058_ESPHome): reverse
  engineering of the AiP33628 display drivers. The display driver is based on his
  `panel-test`.
- [3ATIVE/HU-058-WiFi-Clock](https://github.com/3ative/HU-058-WiFi-Clock): the
  seven-segment font, and the ESP32-C3 Super Mini wiring.

## License

MIT, see `LICENSE`. The display driver is based on misterblack1's public domain
`panel-test`. The seven-segment font comes from 3ATIVE's HU-058-WiFi-Clock (MIT,
Copyright (c) 2026 The Dave).

## AI usage

This project was developed with the help of an AI coding assistant (Claude, by
Anthropic). Design decisions, hardware work and testing were done by the author.
