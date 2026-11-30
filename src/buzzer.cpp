#include "buzzer.h"
#include <driver/ledc.h>
#include <soc/gpio_struct.h>
#include "config.h"
#include "pins.h"

// The tone comes from the LEDC peripheral in hardware. Q1 is a PNP with its
// emitter at +5V, so a 3.3V high would still turn it on: the pin is open drain,
// and "off" means the LEDC idles high, which leaves the pin floating.
static const ledc_mode_t MODE = LEDC_LOW_SPEED_MODE;
static const ledc_channel_t CHANNEL = LEDC_CHANNEL_0;

static bool alarmOn, sounding;
static uint32_t alarmStart, beepUntil;

static void soundOn()
{
	if (!sounding) {
		ledc_set_duty(MODE, CHANNEL, 512);  // 50% of 10 bits
		ledc_update_duty(MODE, CHANNEL);
	}
	sounding = true;
}

static void soundOff()
{
	if (sounding) ledc_stop(MODE, CHANNEL, 1);
	sounding = false;
}

void buzzerBegin()
{
	ledc_timer_config_t t = {};
	t.speed_mode = MODE;
	t.duty_resolution = LEDC_TIMER_10_BIT;
	t.timer_num = LEDC_TIMER_0;
	t.freq_hz = BUZZER_HZ;
	t.clk_cfg = LEDC_AUTO_CLK;
	ledc_timer_config(&t);

	ledc_channel_config_t c = {};
	c.gpio_num = PIN_BUZZER;
	c.speed_mode = MODE;
	c.channel = CHANNEL;
	c.intr_type = LEDC_INTR_DISABLE;
	c.timer_sel = LEDC_TIMER_0;
	c.duty = 0;
	ledc_channel_config(&c);
	ledc_stop(MODE, CHANNEL, 1);
	// Open drain without touching the pin's signal routing (gpio_set_direction would
	// reconnect it to plain GPIO output and cut the LEDC off).
	GPIO.pin[PIN_BUZZER].pad_driver = 1;
}

void buzzerBeep(uint16_t ms)
{
	beepUntil = millis() + ms;
	soundOn();
}

void buzzerAlarm(bool on)
{
	alarmOn = on;
	alarmStart = millis();
	if (!on) soundOff();
}

void buzzerUpdate()
{
	if (alarmOn) {
		// ALARM_BEEPS beeps of ALARM_BEEP_MS with equal gaps, then quiet until the cycle repeats.
		uint16_t p = (millis() - alarmStart) % ALARM_CYCLE_MS;
		if (p < ALARM_BEEPS * 2 * ALARM_BEEP_MS && p % (2 * ALARM_BEEP_MS) < ALARM_BEEP_MS) soundOn();
		else soundOff();
	} else if ((int32_t)(millis() - beepUntil) >= 0) {
		soundOff();
	}
}
