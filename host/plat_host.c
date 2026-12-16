/*
 * PicoRadar - PC test harness: runs the app headless with a scripted
 * key list, canned HTTP replies from host/fixtures and the card from a
 * folder, and saves screenshots (PPM) when asked.
 *
 *   ./pf_host CARD_DIR FIXTURE_DIR OUT_DIR "script"
 *
 * script: space separated steps: a key ("Tab", "Enter", "Esc", "Up",
 * "Down", "Left", "Right", "BS", "Space", a single character, "S-x" for
 * Shift+x), "wN" (run N ms), "shot:NAME" (save OUT_DIR/NAME.ppm)
 * Licence: 0BSD (see COPYING).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include "plat.h"
#include "app.h"

static const char *card, *fixdir, *outdir;
static uint32_t now_ms;
static const uint16_t *last_fb;

void *zw_alloc(size_t s) { return malloc(s); }
void *zw_calloc(size_t s) { return calloc(1, s); }
void zw_free(void *p) { free(p); }
void *zw_realloc(void *p, size_t o, size_t n) { (void)o; return realloc(p, n); }

uint32_t plat_ms(void) { return now_ms; }
void plat_present(const uint16_t *fb) { last_fb = fb; }
int plat_battery(void) { return 87; }
void plat_power_off(void) { exit(0); }
void plat_restart(void) { exit(0); }
void plat_loader_menu(void) { exit(0); }
uint32_t plat_free_mem(void) { return 123456; }
uint32_t plat_cpu_mhz(void) { return 150; }
static uint32_t ping_until;
int plat_sound_busy(void) { return now_ms < ping_until; }
int plat_ping(int which)
{
	static const int ms[] = { 0, 380, 920, 1160, 120 };	/* each with its echo */
	if (which < 1 || which > 4)
		return 1;
	if (plat_sound_busy())
		printf("  (cuts the last one short)\n");
	ping_until = now_ms + (uint32_t)ms[which];
	printf("PING %d at %u ms\n", which, (unsigned)now_ms);
	return 0;
}
static uint8_t *xram;
uint32_t plat_xram_size(void) { return getenv("PF_NO_PSRAM") ? 0 : 8u << 20; }
void plat_xram_read(uint32_t a, void *d, uint32_t n) { if (!xram) xram = calloc(1, 8u << 20); memcpy(d, xram + a, n); }
void plat_xram_write(uint32_t a, const void *s, uint32_t n) { if (!xram) xram = calloc(1, 8u << 20); memcpy(xram + a, s, n); }
const char *plat_xram_state(void) { return "30 MHz"; }

static void shot(const char *name)
{
	char p[512];
	FILE *f;
	snprintf(p, sizeof(p), "%s/%s.ppm", outdir, name);
	f = fopen(p, "wb");
	if (!f || !last_fb)
		return;
	fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
	for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
		uint16_t c = last_fb[i];
		unsigned char rgb[3] = { (unsigned char)((c >> 11) << 3 | (c >> 13)),
					 (unsigned char)(((c >> 5) & 63) << 2 | ((c >> 9) & 3)),
					 (unsigned char)((c & 31) << 3 | ((c >> 2) & 7)) };
		fwrite(rgb, 1, 3, f);
	}
	fclose(f);
	printf("shot %s\n", p);
}

/* ---- keys ---- */
static int qkey[64], qmods[64], qn, qi;

int plat_poll(plat_event_t *e)
{
	if (qi >= qn)
		return 0;
	e->key = qkey[qi];
	e->mods = qmods[qi];
	qi++;
	return 1;
}

static void push(int k, int m)
{
	qn = qi = 0;
	qkey[qn] = k;
	qmods[qn++] = m;
}

/* ---- files ---- */
static void real(const char *path, char *out, size_t n)
{
	snprintf(out, n, "%s%s", card, path);
}

int plat_read_file(const char *path, char *buf, int max)
{
	char p[512];
	FILE *f;
	int n;
	real(path, p, sizeof(p));
	f = fopen(p, "rb");
	if (!f)
		return -1;
	n = (int)fread(buf, 1, (size_t)max - 1, f);
	buf[n] = 0;
	fclose(f);
	return n;
}

int plat_write_file(const char *path, const char *buf, int len)
{
	char p[512];
	FILE *f;
	real(path, p, sizeof(p));
	f = fopen(p, "wb");
	if (!f)
		return -1;
	fwrite(buf, 1, (size_t)len, f);
	fclose(f);
	printf("wrote %s\n", path);
	return 0;
}

void *plat_fopen(const char *path)
{
	char p[512];
	real(path, p, sizeof(p));
	return fopen(p, "rb");
}

int plat_fread_at(void *f, uint32_t off, void *buf, uint32_t n)
{
	if (fseek(f, (long)off, SEEK_SET))
		return -1;
	return (int)fread(buf, 1, n, f);
}

void plat_fclose(void *f) { fclose(f); }

void *plat_wopen(const char *path)
{
	char p[512];
	real(path, p, sizeof(p));
	for (char *s = p + strlen(card) + 1; *s; s++)
		if (*s == '/') {
			*s = 0;
			mkdir(p, 0755);
			*s = '/';
		}
	return fopen(p, "wb");
}
int plat_wwrite(void *f, const void *buf, uint32_t n) { return fwrite(buf, 1, n, f) == n ? 0 : -1; }
int plat_wclose(void *f) { return fclose(f) ? -1 : 0; }
int plat_remove(const char *path)
{
	char p[512];
	real(path, p, sizeof(p));
	return remove(p);
}

typedef struct hdir { DIR *d; char path[512]; } hdir_t;
void *plat_opendir(const char *path)
{
	hdir_t *h = calloc(1, sizeof(*h));
	real(path, h->path, sizeof(h->path));
	h->d = opendir(h->path);
	if (!h->d) {
		free(h);
		return NULL;
	}
	return h;
}
int plat_readdir(void *v, char *name, int *is_dir)
{
	hdir_t *h = v;
	struct dirent *de;
	while ((de = readdir(h->d))) {
		char q[1024];
		struct stat st;
		if (de->d_name[0] == '.')
			continue;
		snprintf(name, 32, "%s", de->d_name);
		snprintf(q, sizeof(q), "%s/%s", h->path, de->d_name);
		*is_dir = !stat(q, &st) && S_ISDIR(st.st_mode);
		return 1;
	}
	return 0;
}
void plat_closedir(void *v)
{
	hdir_t *h = v;
	closedir(h->d);
	free(h);
}

int plat_list_dirs(const char *path, char names[][16], int max)
{
	char p[512];
	DIR *d;
	struct dirent *de;
	int n = 0;
	real(path, p, sizeof(p));
	d = opendir(p);
	if (!d)
		return 0;
	while ((de = readdir(d)) && n < max) {
		char q[1024];
		struct stat st;
		if (de->d_name[0] == '.')
			continue;
		snprintf(q, sizeof(q), "%s/%s", p, de->d_name);
		if (!stat(q, &st) && S_ISDIR(st.st_mode))
			snprintf(names[n++], 16, "%s", de->d_name);
	}
	closedir(d);
	return n;
}

/* ---- network ---- */
static int nstate = NET_OFF;
int net_start(const char *ssid, const char *pass, const char *country)
{
	(void)pass; (void)country;
	nstate = ssid ? NET_UP : NET_NOCONF;
	return 0;
}
int net_state(void) { return nstate; }
const char *net_ip(void) { return nstate == NET_UP ? "192.168.1.77" : ""; }
void net_poll(void) {}

static int scan_t;
int wifi_scan_begin(void) { scan_t = 3; return 0; }
int wifi_scan_poll(wifi_ap_t *out, int max, int *n)
{
	static const wifi_ap_t fake[] = {
		{ { 0x10, 0x20, 0x30, 0x40, 0x50, 0x60 }, -48, 6 },
		{ { 0x10, 0x20, 0x30, 0x40, 0x50, 0x61 }, -60, 11 },
		{ { 0xaa, 0xbb, 0xcc, 0x01, 0x02, 0x03 }, -77, 1 },
	};
	if (--scan_t > 0)
		return 0;
	*n = 3 < max ? 3 : max;
	memcpy(out, fake, sizeof(fake));
	return 1;
}

static char *body;
static long body_len, body_pos;
static int hstatus, hbusy;
static http_sink_fn hsink;
static void *harg;

int http_begin(const char *url, const char *post, http_sink_fn sink, void *arg)
{
	const char *fx = "missing.json";
	char p[512];
	FILE *f;
	printf("HTTP %s %s%s%s\n", post ? "POST" : "GET", url, post ? "  body: " : "", post ? post : "");
	if (strstr(url, "arcgisonline"))
		fx = "tile.jpg";
	else if (strstr(url, ".png"))
		fx = "tile.png";
	else if (strstr(url, "/v2/point") || strstr(url, "aircraft.json") || strstr(url, "/api/v3/"))
		fx = "ac.json";
	else if (strstr(url, "adsbdb.com/v0/callsign"))
		fx = "route.json";
	else if (strstr(url, "adsbdb.com/v0/aircraft"))
		fx = "info.json";
	else if (strstr(url, "beacondb"))
		fx = "beacon.json";
	else if (strstr(url, "ip-api"))
		fx = "ip.json";
	else if (strstr(url, "postcodes.io"))
		fx = "postcode.json";
	else if (strstr(url, "openwaters.io"))
		fx = "ships.json";
	snprintf(p, sizeof(p), "%s/%s", fixdir, fx);
	if (!strcmp(fx, "ships.json")) {	/* ships moving, if there is a sequence */
		static int sth;
		char q[512];
		snprintf(q, sizeof(q), "%s/shipseq/ships_%d.json", fixdir, sth);
		if (!access(q, R_OK)) {
			snprintf(p, sizeof(p), "%s", q);
			sth++;
		}
	}
	if (!strcmp(fx, "ac.json")) {	/* a moving sequence, if there is one */
		static int nth;
		char q[512];
		snprintf(q, sizeof(q), "%s/seq/ac_%d.json", fixdir, nth);
		if (!access(q, R_OK)) {
			snprintf(p, sizeof(p), "%s", q);
			nth++;
		}
	}
	free(body);
	body = NULL;
	f = fopen(p, "rb");
	hstatus = f ? 200 : 404;
	if (getenv("PF_SHIPS_STATUS") && !strcmp(fx, "ships.json"))
		hstatus = atoi(getenv("PF_SHIPS_STATUS"));
	if (getenv("PF_TEST_429") && !strcmp(fx, "ac.json"))
		hstatus = 429;
	if (strstr(url, "airplanes.live"))
		hstatus = 403;	/* as it is now for non-feeders */
	body_len = 0;
	if (f) {
		fseek(f, 0, SEEK_END);
		body_len = ftell(f);
		fseek(f, 0, SEEK_SET);
		body = malloc((size_t)body_len + 1);
		body_len = (long)fread(body, 1, (size_t)body_len, f);
		fclose(f);
	}
	body_pos = 0;
	hsink = sink;
	harg = arg;
	hbusy = 1;
	return 0;
}

int http_poll(void)
{
	if (!hbusy)
		return HTTP_IDLE;
	/* odd sized pieces, to exercise the streaming parser */
	for (int k = 0; k < 8 && body_pos < body_len; k++) {
		long n = body_len - body_pos < 97 ? body_len - body_pos : 97;
		hsink(harg, body + body_pos, (int)n);
		body_pos += n;
	}
	if (body_pos >= body_len) {
		hbusy = 0;
		return HTTP_DONE;
	}
	return HTTP_BUSY;
}

void http_keepalive(int on) { (void)on; }
void http_header(const char *line) { if (line && *line) printf("  header: %s\n", line); }
int http_reply_header(const char *name, char *out, int max)
{
	if (getenv("PF_TEST_429") && !strcmp(name, "Retry-After")) {
		snprintf(out, (size_t)max, "1800");
		return 4;
	}
	out[0] = 0;
	return -1;
}
int http_status(void) { return hstatus; }
const char *http_error(void) { return "test error"; }
void http_abort(void) { hbusy = 0; }

static void run(int ms)
{
	for (int t = 0; t < ms; t += 20) {
		app_step();
		now_ms += 20;
	}
}

static int keyname(const char *s, int *mods)
{
	*mods = 0;
	if (!strncmp(s, "S-", 2) && s[2]) {
		*mods = KM_SHIFT;
		s += 2;
	}
	if (!strcmp(s, "Tab")) return K_TAB;
	if (!strcmp(s, "Enter")) return K_ENTER;
	if (!strcmp(s, "Esc")) return K_ESC;
	if (!strcmp(s, "Up")) return K_UP;
	if (!strcmp(s, "Down")) return K_DOWN;
	if (!strcmp(s, "Left")) return K_LEFT;
	if (!strcmp(s, "Right")) return K_RIGHT;
	if (!strcmp(s, "BS")) return K_BS;
	if (!strcmp(s, "Space")) return ' ';
	if (!strcmp(s, "F1")) return K_F1;
	return (unsigned char)s[0];
}

int main(int argc, char **argv)
{
	char *script, *tok;
	if (argc < 5) {
		fprintf(stderr, "usage: pf_host CARD FIXTURES OUT \"script\"\n");
		return 1;
	}
	card = argv[1];
	fixdir = argv[2];
	outdir = argv[3];
	now_ms = 1000;
	app_init();
	run(200);
	script = strdup(argv[4]);
	for (tok = strtok(script, " "); tok; tok = strtok(NULL, " ")) {
		if (tok[0] == 'w' && isdigit((unsigned char)tok[1]))
			run(atoi(tok + 1));
		else if (!strncmp(tok, "shot:", 5)) {
			run(100);
			shot(tok + 5);
		} else if (!strncmp(tok, "type:", 5)) {
			for (const char *c = tok + 5; *c; c++) {
				push(*c == '_' ? ' ' : *c, 0);
				run(40);
			}
		} else {
			int m, k = keyname(tok, &m);
			push(k, m);
			run(60);
		}
	}
	return 0;
}
