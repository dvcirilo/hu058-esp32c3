// ESP32-C3 Super Mini -> HU-058 MCU socket (U4). Wiring table in README.md.
// GPIO2, 8 and 9 are strapping pins: only signals that idle high go there.
#pragma once

// Display: two AiP33628 buses, written together through the GPIO set/clear registers.
#define PIN_DISP1_CLK   4   // socket 16, driver 1 clock
#define PIN_DISP1_DATA  5   // socket 5,  driver 1 data
#define PIN_DISP2_CLK   6   // socket 1,  driver 2 clock
#define PIN_DISP2_DATA  7   // socket 2,  driver 2 data

// DS1302 RTC (3-wire). Its inputs have 40K pull-downs, so they stay off the strapping pins.
#define PIN_RTC_CE      0   // socket 14, RST
#define PIN_RTC_SCLK    20  // socket 12
#define PIN_RTC_IO      21  // socket 13, bidirectional, through a 4.7K series resistor

// AHT20/30 and optional BMP280 on I2C. The bus pull-ups keep GPIO8/9 high at boot.
#define PIN_SDA         8   // also the on-board LED, which flickers with bus traffic
#define PIN_SCL         9   // also the BOOT button

// Buzzer: open drain, through R5 to the PNP base. High impedance = off, low = on.
#define PIN_BUZZER      2   // socket 11

// LDR divider: R1 moved to 3V3 (see README), ADC1.
#define PIN_LDR         1   // socket 4

// Buttons to GND, internal pull-ups.
#define PIN_BTN_UP      10  // socket 9,  SW2, bottom button: menu / next
#define PIN_BTN_DOWN    3   // socket 10, SW1, top button: adjust / brightness

// Free: none. GPIO18/19 are the USB port.
