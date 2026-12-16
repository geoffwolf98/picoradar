/*
 * PicoRadar - the radar's sonar pings on the PicoCalc's speakers: PWM on
 * GP26 / GP27 (one slice, as simimod uses them), each sample worked out in
 * a 16 kHz timer interrupt only while a ping sounds.  No sample buffer:
 * an echo is the same ping again, later and quieter.  A new ping while one
 * sounds takes over: the old one fades out in 2 ms (no click), then the new
 * one starts.
 * Licence: 0BSD (see COPYING).
 */
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/pwm.h"
#include "hardware/gpio.h"
#include "plat.h"

#define PIN_L    26
#define PIN_R    27
#define WRAP     1023		/* 10 bit: carrier = clk_sys / 1024 */
#define MID      512
#define RATE     16000
#define RISE     (RATE * 3 / 1000)	/* 3 ms */

/* the sounds (the same numbers as the demo WAVs) */
static const struct sound {
	float freq, decay_s, sweep, harm, echo, amp;
	int ms, echo_ms;
} sounds[] = {
	{ 1100, 0.085f, 0.00f, 0.00f, 0.00f, 0.70f, 380, 0 },	/* 1 classic */
	{ 750, 0.160f, 0.00f, 0.00f, 0.35f, 0.80f, 700, 220 },	/* 2 deep sonar */
	{ 1000, 0.220f, 0.06f, 0.15f, 0.40f, 0.80f, 900, 260 },	/* 3 submarine */
	{ 1600, 0.030f, 0.00f, 0.00f, 0.00f, 0.80f, 120, 0 },	/* 4 blip */
};

typedef struct voice {
	uint32_t phase, base;	/* phase step at freq */
	float env, sw;		/* envelope; what's left of the pitch sweep */
	int n, start;		/* samples played; the sample it starts at */
	float gain;
} voice_t;

static uint slice;
static int ready;
static volatile int playing;
static repeating_timer_t timer;
static int16_t sine[256];
static voice_t vo[2];		/* the ping and its echo */
static const struct sound *cur;
static float decay, swdecay;
static int t, len, ping_len;
static volatile int pending;	/* a ping waiting for the old one to fade out */
static int fade;		/* samples of that fade left */
static float dec_tab[4];	/* each sound's decay per sample (no expf in the interrupt) */
#define FADE 32		/* 2 ms */

static void start(int which)
{
	cur = &sounds[which - 1];
	decay = dec_tab[which - 1];
	ping_len = RATE * cur->ms / 1000;
	len = ping_len + RATE * cur->echo_ms / 1000;
	for (int i = 0; i < 2; i++) {
		vo[i].phase = 0;
		vo[i].base = (uint32_t)(cur->freq * 4294967296.0f / RATE);
		vo[i].env = 1.0f;
		vo[i].sw = 1.0f;
		vo[i].n = 0;
		vo[i].start = i ? RATE * cur->echo_ms / 1000 : 0;
		vo[i].gain = i ? cur->echo : 1.0f;
	}
	t = 0;
}

static inline float voice_next(voice_t *v)
{
	float x;
	if (t < v->start || v->n >= ping_len)
		return 0;
	x = sine[v->phase >> 24];
	if (cur->harm > 0)
		x = (x + cur->harm * sine[(v->phase << 1) >> 24]) / (1 + cur->harm);
	x *= v->n < RISE ? (float)v->n / RISE : v->env;
	if (v->n >= RISE)
		v->env *= decay;
	v->phase += cur->sweep > 0 ? (uint32_t)(v->base * (1 + cur->sweep * v->sw)) : v->base;
	v->sw *= swdecay;
	v->n++;
	return x * v->gain;
}

static bool __not_in_flash_func(tick)(repeating_timer_t *rt)
{
	int v;
	(void)rt;
	float x;
	if (!playing)
		return false;
	x = (voice_next(&vo[0]) + voice_next(&vo[1])) * cur->amp / 64;	/* to about +-511 */
	if (pending) {	/* a new ping: fade this one out, then start it */
		x *= (float)fade / FADE;
		if (--fade <= 0) {
			start(pending);
			pending = 0;
		}
	}
	v = MID + (int)x;
	if (v < 0)
		v = 0;
	if (v > WRAP)
		v = WRAP;
	pwm_set_both_levels(slice, (uint16_t)v, (uint16_t)v);
	if (++t >= len) {
		pwm_set_both_levels(slice, MID, MID);
		playing = 0;
		return false;
	}
	return true;
}

static void sound_init(void)
{
	pwm_config pc;
	for (int i = 0; i < 256; i++)
		sine[i] = (int16_t)(32000 * sinf(i * 6.2831853f / 256));
	gpio_set_function(PIN_L, GPIO_FUNC_PWM);
	gpio_set_function(PIN_R, GPIO_FUNC_PWM);
	slice = pwm_gpio_to_slice_num(PIN_L);
	pc = pwm_get_default_config();
	pwm_config_set_wrap(&pc, WRAP);
	pwm_config_set_clkdiv_int(&pc, 1);
	pwm_init(slice, &pc, false);
	pwm_set_both_levels(slice, 0, 0);
	pwm_set_enabled(slice, true);
	for (int lvl = 0; lvl <= MID; lvl += 4) {	/* slowly to the middle: no thump */
		pwm_set_both_levels(slice, (uint16_t)lvl, (uint16_t)lvl);
		sleep_us(200);
	}
	for (int i = 0; i < 4; i++)
		dec_tab[i] = expf(-1.0f / (RATE * sounds[i].decay_s));
	swdecay = expf(-1.0f / (RATE * 0.05f));
	ready = 1;
}

int plat_sound_busy(void)
{
	return playing;
}

int plat_ping(int which)
{
	if (which < 1 || which > (int)(sizeof(sounds) / sizeof(sounds[0])))
		return 1;
	if (!ready)
		sound_init();
	if (playing) {	/* take over: the interrupt fades the old one and starts this */
		fade = FADE;
		pending = which;
		return 0;
	}
	start(which);
	pending = 0;
	playing = 1;
	if (!add_repeating_timer_us(-1000000 / RATE, tick, NULL, &timer)) {
		playing = 0;
		return 1;
	}
	return 0;
}
