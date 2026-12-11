/*
 * PicoRadar - the PicoCalc (Pico 2 W) platform: LCD, keyboard, SD card
 * (FatFs), power, then the app's main loop.
 * Licence: 0BSD (see COPYING).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include "pico/stdlib.h"
#include "hardware/watchdog.h"
#include "hardware/clocks.h"
#include "hardware/vreg.h"
#include "ff.h"
#include "lcd.h"
#include "kbd.h"
#include "sd.h"
#include "psram.h"
#include "plat.h"
#include "app.h"

void *zw_alloc(size_t s) { return malloc(s); }
void *zw_calloc(size_t s) { return calloc(1, s); }
void zw_free(void *p) { free(p); }
void *zw_realloc(void *p, size_t o, size_t n) { (void)o; return realloc(p, n ? n : 1); }

static FATFS fs;
static int card_ok;
static int xram_ok;
static int asked;		/* keyboard FIFO register selected, waiting to read */
static uint32_t asked_at;

/* ------------------------------------------------------------------ */
/* screen, time, power */

void plat_present(const uint16_t *fb) { lcd_present(fb); }
uint32_t plat_ms(void) { return to_ms_since_boot(get_absolute_time()); }

int plat_battery(void)
{
	/* the keyboard controller: low 7 bits percent, bit 7 charging */
	static int last = -1;
	static uint32_t at;
	static int read;
	if (!asked && (!read || plat_ms() - at >= 30000)) {
		int b = kbd_battery();
		read = 1;
		at = plat_ms();
		last = b < 0 || (b & 0x7f) > 100 ? -1 : b;
	}
	return last;
}

void plat_power_off(void)
{
	/* the keyboard's power chip cuts the power after 6 s */
	uint32_t t0 = plat_ms();
	kbd_power_off(6);
	while (plat_ms() - t0 < 12000)
		sleep_ms(100);
}

#define RESTART_MAGIC 0x50464c54u	/* "PFLT" */
void plat_restart(void)
{
	watchdog_hw->scratch[0] = RESTART_MAGIC;
	watchdog_reboot(0, 0, 10);
	for (;;)
		tight_loop_contents();
}

#define LOADER_MENU_MAGIC 0xe98cc638u	/* pelrun's uf2loader: open its menu */
void plat_loader_menu(void)
{
	watchdog_hw->scratch[0] = LOADER_MENU_MAGIC;
	watchdog_hw->scratch[1] = 1;
	watchdog_reboot(0, 0, 10);
	for (;;)
		tight_loop_contents();
}

uint32_t plat_cpu_mhz(void)
{
	return (clock_get_hz(clk_sys) + 500000) / 1000000;
}

/* cpu_mhz=200 in the settings: 200 MHz at 1.15 V (the stock 150 MHz
 * otherwise).  Read before anything else is set up, since the SPI and I2C
 * speeds come from the system clock. */
static void set_clock(void)
{
	char t[1400];
	FIL f;
	UINT n = 0;
	if (f_open(&f, "/PICORADAR/PICORADAR.CFG", FA_READ) != FR_OK)
		return;
	f_read(&f, t, sizeof(t) - 1, &n);
	f_close(&f);
	t[n] = 0;
	if (!strstr(t, "cpu_mhz=200"))
		return;
	vreg_set_voltage(VREG_VOLTAGE_1_15);
	sleep_ms(10);
	if (set_sys_clock_khz(200000, false))
		sd_reclock();
}

uint32_t plat_free_mem(void)
{
	extern char __StackLimit;
	struct mallinfo m = mallinfo();
	char *top = sbrk(0);
	return (uint32_t)m.fordblks + (top < &__StackLimit ? (uint32_t)(&__StackLimit - top) : 0);
}

uint32_t plat_xram_size(void) { return xram_ok ? PSRAM_SIZE : 0; }
void plat_xram_read(uint32_t a, void *d, uint32_t n) { psram_read(a, d, n); }
void plat_xram_write(uint32_t a, const void *s, uint32_t n) { psram_write(a, s, n); }
const char *plat_xram_state(void) { return psram_state(); }

/* ------------------------------------------------------------------ */
/* keyboard */

static int mods;
static uint32_t last_kbd;

static int map_code(int c)
{
	switch (c) {
	case KC_ENTER: return K_ENTER;
	case KC_BS: return K_BS;
	case KC_TAB: return K_TAB;
	case KC_ESC: return K_ESC;
	case KC_UP: return K_UP;
	case KC_DOWN: return K_DOWN;
	case KC_LEFT: return K_LEFT;
	case KC_RIGHT: return K_RIGHT;
	case KC_HOME: return K_HOME;
	case KC_END: return K_END;
	case KC_PGUP: return K_PGUP;
	case KC_PGDN: return K_PGDN;
	case KC_DEL: return K_DEL;
	case KC_INS: return K_INS;
	case KC_BREAK: return K_ESC;
	}
	if (c >= KC_F1 && c <= KC_F5)
		return K_F1 + (c - KC_F1);
	if (c >= 32 && c < 127)
		return c;
	return -1;
}

static int repeats(int k)
{
	return k == K_UP || k == K_DOWN || k == K_LEFT || k == K_RIGHT || k == K_PGUP ||
	       k == K_PGDN || k == K_BS || k == '+' || k == '-' || k == '=';
}

int plat_poll(plat_event_t *e)
{
	int code, state, k, bit, r;
	uint32_t t = plat_ms();
	/* the controller wants about 16 ms between selecting the FIFO
	 * register and reading it: ask, and come back for the answer */
	if (!asked) {
		if (t - last_kbd < 20)
			return 0;
		if (kbd_fifo_ask() == 0) {
			asked = 1;
			asked_at = t;
		}
		last_kbd = t;
		return 0;
	}
	if (t - asked_at < 16)
		return 0;
	asked = 0;
	r = kbd_fifo_get(&code, &state);
	if (r <= 0)
		return 0;
	last_kbd = 0;	/* more may be waiting: ask again straight away */
	bit = (code == KC_SHL || code == KC_SHR) ? KM_SHIFT : code == KC_CTRL ? KM_CTRL :
	      code == KC_ALT ? KM_ALT : 0;
	if (bit) {
		if (state == KS_PRESSED || state == KS_HOLD)
			mods |= bit;
		else if (state == KS_RELEASED)
			mods &= ~bit;
		return 0;
	}
	k = map_code(code);
	if (k < 0)
		return 0;
	if (state == KS_PRESSED || (state == KS_HOLD && repeats(k))) {
		e->key = k;
		e->mods = mods;
		return 1;
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* files */

int plat_read_file(const char *path, char *buf, int max)
{
	FIL f;
	UINT n = 0;
	if (!card_ok || f_open(&f, path, FA_READ) != FR_OK)
		return -1;
	f_read(&f, buf, (UINT)max - 1, &n);
	f_close(&f);
	buf[n] = 0;
	return (int)n;
}

int plat_write_file(const char *path, const char *buf, int len)
{
	FIL f;
	UINT n = 0;
	if (!card_ok)
		return -1;
	f_mkdir("/PICORADAR");
	if (f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
		return -1;
	f_write(&f, buf, (UINT)len, &n);
	f_close(&f);
	return n == (UINT)len ? 0 : -1;
}

/* make the folders on the way to path */
static void make_dirs(const char *path)
{
	char p[96];
	snprintf(p, sizeof(p), "%s", path);
	for (char *s = p + 1; *s; s++)
		if (*s == '/') {
			*s = 0;
			f_mkdir(p);
			*s = '/';
		}
}

void *plat_wopen(const char *path)
{
	FIL *f;
	if (!card_ok)
		return NULL;
	f = malloc(sizeof(*f));
	if (!f)
		return NULL;
	make_dirs(path);
	if (f_open(f, path, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) {
		free(f);
		return NULL;
	}
	return f;
}

int plat_wwrite(void *f, const void *buf, uint32_t n)
{
	UINT w = 0;
	return f_write(f, buf, n, &w) == FR_OK && w == n ? 0 : -1;
}

int plat_wclose(void *f)
{
	int r = f_close(f) == FR_OK ? 0 : -1;
	free(f);
	return r;
}

int plat_remove(const char *path)
{
	return card_ok && f_unlink(path) == FR_OK ? 0 : -1;
}

/* an open file with its cluster map, so seeking about in big pack files
 * doesn't walk the FAT chain from the start each time */
typedef struct pfile {
	FIL f;
	DWORD clmt[64];
} pfile_t;

void *plat_fopen(const char *path)
{
	pfile_t *p;
	if (!card_ok)
		return NULL;
	p = malloc(sizeof(*p));
	if (!p)
		return NULL;
	if (f_open(&p->f, path, FA_READ) != FR_OK) {
		free(p);
		return NULL;
	}
	p->clmt[0] = sizeof(p->clmt) / sizeof(p->clmt[0]);
	p->f.cltbl = p->clmt;
	if (f_lseek(&p->f, CREATE_LINKMAP) != FR_OK)
		p->f.cltbl = NULL;	/* too fragmented: plain seeks */
	return p;
}

int plat_fread_at(void *fp, uint32_t off, void *buf, uint32_t n)
{
	pfile_t *p = fp;
	UINT got = 0;
	if (f_lseek(&p->f, off) != FR_OK)
		return -1;
	if (f_read(&p->f, buf, n, &got) != FR_OK)
		return -1;
	return (int)got;
}

void plat_fclose(void *fp)
{
	pfile_t *p = fp;
	f_close(&p->f);
	free(p);
}

void *plat_opendir(const char *path)
{
	DIR *d;
	if (!card_ok)
		return NULL;
	d = malloc(sizeof(*d));
	if (d && f_opendir(d, path) != FR_OK) {
		free(d);
		d = NULL;
	}
	return d;
}

int plat_readdir(void *d, char *name, int *is_dir)
{
	FILINFO fi;
	for (;;) {
		if (f_readdir(d, &fi) != FR_OK || !fi.fname[0])
			return 0;
		if (fi.fname[0] == '.')
			continue;
		snprintf(name, 32, "%s", fi.fname);
		*is_dir = (fi.fattrib & AM_DIR) != 0;
		return 1;
	}
}

void plat_closedir(void *d)
{
	f_closedir(d);
	free(d);
}

int plat_list_dirs(const char *path, char names[][16], int max)
{
	DIR d;
	FILINFO fi;
	int n = 0;
	if (!card_ok || f_opendir(&d, path) != FR_OK)
		return 0;
	while (n < max && f_readdir(&d, &fi) == FR_OK && fi.fname[0]) {
		if ((fi.fattrib & AM_DIR) && fi.fname[0] != '.' && strlen(fi.fname) < 16)
			snprintf(names[n++], 16, "%s", fi.fname);
	}
	f_closedir(&d);
	return n;
}

/* ------------------------------------------------------------------ */

/* mbedTLS's handshake (ECDHE, RSA and ECDSA checks) needs far more than
 * the 4 KB main stack in SCRATCH_Y: the app runs on a 24 KB one in RAM,
 * with the stack limit register moved to its bottom */
#define APP_STACK (24 * 1024)
static uint8_t app_stack[APP_STACK] __attribute__((aligned(8)));

static void __attribute__((noinline)) run_on_stack(void (*fn)(void), uint8_t *top, uint8_t *limit)
{
	__asm volatile(
		"mrs r5, msplim\n"
		"msr msplim, %2\n"
		"mov r4, sp\n"
		"mov sp, %1\n"
		"blx %0\n"
		"mov sp, r4\n"
		"msr msplim, r5\n"
		: : "r"(fn), "r"(top), "r"(limit)
		: "r0", "r1", "r2", "r3", "r4", "r5", "r12", "lr", "memory", "cc");
}

static void app_loop(void)
{
	app_init();
	for (;;)
		app_step();
}

int main(void)
{
	card_ok = f_mount(&fs, "", 1) == FR_OK;
	if (card_ok) {
		/* PicoRadar was PicoFlight: take over its folder (settings, map
		 * packs, tile cache) the first time */
		FILINFO fi;
		if (f_stat("/PICORADAR", &fi) != FR_OK && f_stat("/PICOFLT", &fi) == FR_OK &&
		    f_rename("/PICOFLT", "/PICORADAR") == FR_OK)
			f_rename("/PICORADAR/PFLIGHT.CFG", "/PICORADAR/PICORADAR.CFG");
		set_clock();
	}	/* first: everything below takes its speeds from it */
	lcd_init();
	kbd_init();
	/* PSRAM before Wi-Fi: both drive their chips with PIO */
	xram_ok = psram_boot() == 0;
	app_message("PicoRadar " PF_VERSION, "Starting...", NULL);
	if (!card_ok)
		app_message("PicoRadar " PF_VERSION, "No SD card", "Settings and maps need the card.");
	run_on_stack(app_loop, app_stack + APP_STACK, app_stack + 64);
	return 0;
}
