// The LDR's resistance falls roughly as a power of the light level, and we see
// brightness logarithmically, so everything works on log(resistance):
//   1. ADC millivolts -> x = ln(R_ldr / 10K)
//   2. Smooth x: fast when the room gets brighter, slow when it gets darker
//      (eyes adapt to light quickly and to dark slowly).
//   3. Map x between the dark and bright anchors to t = 0..1.
//   4. Current = min + (max - min) * t^LIGHT_GAMMA, so more steps go to the dim end.
//   5. Hysteresis, so the step never flickers between two neighbours.
#include "light.h"
#include "config.h"
#include "pins.h"

static float xSmooth, stepF;
static uint8_t step;
static int lastMv;

static float logR(int mv)
{
	mv = constrain(mv, 1, (int)LDR_SUPPLY_MV - 1);
	return logf(mv / (LDR_SUPPLY_MV - mv) * LDR_PULLUP_OHM / 10000.0f);  // ln(R / 10K)
}

static const float X_BRIGHT = logf(LDR_BRIGHT_OHM / 10000.0f), X_DARK = logf(LDR_DARK_OHM / 10000.0f);

static float targetStep(float x)
{
	float t = constrain((X_DARK - x) / (X_DARK - X_BRIGHT), 0.0f, 1.0f);
	return STEP_MIN + (STEP_MAX - STEP_MIN) * powf(t, LIGHT_GAMMA);
}

void lightBegin()
{
	analogReadResolution(12);
	analogSetPinAttenuation(PIN_LDR, ADC_11db);  // 0..~2.5V calibrated
	lastMv = analogReadMilliVolts(PIN_LDR);
	xSmooth = logR(lastMv);
	stepF = targetStep(xSmooth);
	step = (uint8_t)(stepF + 0.5f);
}

uint8_t lightUpdate()
{
	lastMv = analogReadMilliVolts(PIN_LDR);
	float x = logR(lastMv);
	xSmooth += (x - xSmooth) * (x < xSmooth ? LIGHT_RISE : LIGHT_FALL);  // lower R = brighter
	stepF = targetStep(xSmooth);
	if (fabsf(stepF - step) > LIGHT_HYST) step = (uint8_t)(stepF + 0.5f);
	return step;
}

void lightDebug()
{
	Serial.printf("LDR %dmV %.0fohm  step %.2f -> %u\n", lastMv, 10000.0f * expf(logR(lastMv)), stepF, step);
}
