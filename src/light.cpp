// The LDR's resistance falls roughly as a power of the light level, and we see
// brightness logarithmically, so everything works on log(resistance):
//   1. ADC millivolts -> x = ln(R_ldr / 10K)
//   2. Smooth x: fast when the room gets brighter, slow when it gets darker
//      (eyes adapt to light quickly and to dark slowly). 50 small updates a
//      second make this the fade the display shows.
//   3. Map x between the dark and bright anchors to t = 0..1.
//   4. Brightness = min + (max - min) * t^LIGHT_GAMMA, so more of the range goes to the dim end.
#include "light.h"
#include "config.h"
#include "pins.h"

static float xSmooth, ma;
static int lastMv;

static float logR(int mv)
{
	mv = constrain(mv, 1, (int)LDR_SUPPLY_MV - 1);
	return logf(mv / (LDR_SUPPLY_MV - mv) * LDR_PULLUP_OHM / 10000.0f);  // ln(R / 10K)
}

static const float X_BRIGHT = logf(LDR_BRIGHT_OHM / 10000.0f), X_DARK = logf(LDR_DARK_OHM / 10000.0f);
// Share of the remaining distance covered per sample, for the fade time constants.
static const float K_RISE = 1.0f - expf(-LIGHT_MS / 1000.0f / LIGHT_RISE_S);
static const float K_FALL = 1.0f - expf(-LIGHT_MS / 1000.0f / LIGHT_FALL_S);

static float targetMa(float x)
{
	float t = constrain((X_DARK - x) / (X_DARK - X_BRIGHT), 0.0f, 1.0f);
	return AUTO_MIN_MA + (AUTO_MAX_MA - AUTO_MIN_MA) * powf(t, LIGHT_GAMMA);
}

void lightBegin()
{
	analogReadResolution(12);
	analogSetPinAttenuation(PIN_LDR, ADC_11db);  // 0..~2.5V calibrated
	lastMv = analogReadMilliVolts(PIN_LDR);
	xSmooth = logR(lastMv);
	ma = targetMa(xSmooth);
}

float lightUpdate()
{
	lastMv = analogReadMilliVolts(PIN_LDR);
	float x = logR(lastMv);
	xSmooth += (x - xSmooth) * (x < xSmooth ? K_RISE : K_FALL);  // lower R = brighter
	ma = targetMa(xSmooth);
	return ma;
}

int lightMv()
{
	return lastMv;
}

void lightDebug()
{
	Serial.printf("LDR %dmV %.0fohm  %.2fmA\n", lastMv, 10000.0f * expf(logR(lastMv)), ma);
}
