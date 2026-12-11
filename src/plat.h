/*
 * PicoRadar - what each platform (PicoCalc, PC test harness) provides
 * to the app: screen, keys, files, Wi-Fi and HTTP(S).
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_PLAT_H
#define PF_PLAT_H

#include <stdint.h>

#define SCREEN_W 320
#define SCREEN_H 320

/* keys: printable ASCII as itself, the rest below */
enum {
	K_BS = 8, K_TAB = 9, K_ENTER = 13, K_ESC = 27, K_DEL = 127,
	K_UP = 0x100, K_DOWN, K_LEFT, K_RIGHT, K_HOME, K_END, K_PGUP, K_PGDN,
	K_F1, K_F2, K_F3, K_F4, K_F5, K_INS,
};
#define KM_SHIFT 1
#define KM_CTRL  2
#define KM_ALT   4

typedef struct plat_event {
	int key;		/* 0: none */
	int mods;		/* KM_ flags */
} plat_event_t;

/* the screen: SCREEN_W x SCREEN_H RGB565 pixels, row by row */
void plat_present(const uint16_t *fb);
int plat_poll(plat_event_t *e);		/* 0: no key waiting */
uint32_t plat_ms(void);
int plat_battery(void);			/* percent (+128 charging), -1 unknown */
void plat_power_off(void);
void plat_restart(void);
void plat_loader_menu(void);		/* back to the UF2 loader's menu */
uint32_t plat_free_mem(void);
uint32_t plat_cpu_mhz(void);
/* the radar's ping, sound 1..4: 0 started, 1 skipped (one still sounding) */
int plat_ping(int which);
int plat_sound_busy(void);		/* the clock it is running at */

/* extra RAM (the PicoCalc's PSRAM), not in the address space: copied in
 * and out.  Size 0: none (it failed its check). */
uint32_t plat_xram_size(void);
void plat_xram_read(uint32_t addr, void *dst, uint32_t n);
void plat_xram_write(uint32_t addr, const void *src, uint32_t n);
const char *plat_xram_state(void);

/* files: absolute paths on the card, "/PICORADAR/PICORADAR.CFG" */
int plat_read_file(const char *path, char *buf, int max);	/* length, -1; NUL ended */
int plat_write_file(const char *path, const char *buf, int len);	/* 0 ok */
void *plat_fopen(const char *path);					/* NULL: missing */
int plat_fread_at(void *f, uint32_t off, void *buf, uint32_t n);	/* bytes read */
void plat_fclose(void *f);
/* writing (the tile cache): folders are made as needed */
void *plat_wopen(const char *path);
int plat_wwrite(void *f, const void *buf, uint32_t n);	/* 0 ok */
int plat_wclose(void *f);				/* 0 ok */
int plat_remove(const char *path);	/* a file or an empty folder */
/* walking a folder: entries one by one (name up to 31 characters) */
void *plat_opendir(const char *path);
int plat_readdir(void *d, char *name, int *is_dir);	/* 1: got one, 0: no more */
void plat_closedir(void *d);
/* names of the folders in path (up to 15 characters each) */
int plat_list_dirs(const char *path, char names[][16], int max);

/* Wi-Fi */
enum { NET_OFF, NET_JOINING, NET_UP, NET_NOCONF, NET_BADAUTH, NET_NONET, NET_FAIL };
int net_start(const char *ssid, const char *pass, const char *country);
int net_state(void);
const char *net_ip(void);
void net_poll(void);		/* call often */

typedef struct wifi_ap {
	uint8_t bssid[6];
	int8_t rssi;
	uint8_t channel;
} wifi_ap_t;
int wifi_scan_begin(void);			/* 0 ok */
int wifi_scan_poll(wifi_ap_t *out, int max, int *n);	/* 1 when finished */

/* HTTP and HTTPS: one request at a time.  The body (de-chunked) goes to
 * sink as it arrives. */
typedef void (*http_sink_fn)(void *arg, const char *data, int len);
enum { HTTP_IDLE, HTTP_BUSY, HTTP_DONE, HTTP_FAIL };
int http_begin(const char *url, const char *post_json, http_sink_fn sink, void *arg);
/* keep the connection open after the next request (map tiles: many
 * requests to one server); the next request to the same server reuses it */
void http_keepalive(int on);
int http_poll(void);		/* HTTP_*; DONE/FAIL once, then IDLE */
int http_status(void);		/* 200 ... of the finished request */
/* a header of the finished request's reply ("Retry-After"); -1: none */
int http_reply_header(const char *name, char *out, int max);
/* one more request header ("x-api-key: ...") for the next request only */
void http_header(const char *line);
const char *http_error(void);	/* why it failed */
void http_abort(void);

#endif
