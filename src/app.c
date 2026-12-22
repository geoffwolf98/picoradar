/*
 * PicoRadar - a flight tracker for the PicoCalc: live aircraft from a
 * local ADS-B receiver (readsb / dump1090 / tar1090) or the free
 * community feeds (airplanes.live, adsb.lol, adsb.fi), drawn over map
 * tiles from the card, with routes from adsbdb.com.  Home position by
 * hand, UK postcode (postcodes.io), a Wi-Fi scan (beacondb.net) or the
 * internet address (ip-api.com).  No keys or accounts needed.
 * Licence: 0BSD (see COPYING).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include "app.h"
#include "plat.h"
#include "fb.h"
#include "font.h"
#include "adsb.h"
#include "geo.h"
#include "json.h"
#include "tiles.h"
#include "tiledec.h"
#include "kinds.h"
#include "cache.h"
#include "ships.h"

#define CFG_PATH  "/PICORADAR/PICORADAR.CFG"
#define WIFI_PATH "/config_ftp.conf"	/* shared with PicoCalc_FTP, simimod, PicoC64 */
#define TOP_H     18
#define XRAM_MAP  0		/* the map picture in PSRAM (200 KB) */
#define UA        "PicoRadar/" PF_VERSION " (PicoCalc)"

/* ------------------------------------------------------------------ */
/* settings */

enum { SRC_LOCAL, SRC_AIRPLANES, SRC_ADSBLOL, SRC_ADSBFI, SRC_COUNT };
static const char *const src_name[] = { "local", "airplanes.live", "adsb.lol", "adsb.fi" };
static const char *const src_key[] = { "local", "airplanes", "adsblol", "adsbfi" };
static const int radii[] = { 10, 25, 50, 100, 150, 250 };
static const char *const label_name[] = { "all", "selected", "off" };
enum { VIEW_MAP, VIEW_RADAR };
static const char *const ping_name[] = { "off", "classic", "deep", "submarine", "blip" };
static const char *const ping_desc[] = { "off", "classic ping", "deep sonar", "submarine", "short blip" };
enum { SHOW_ALL, SHOW_MIL, SHOW_AIRLINERS, SHOW_CARGO, SHOW_PRIVATE, SHOW_HELI, SHOW_AIRLINE, SHOW_COUNT };
static const char *const show_key[] = { "all", "military", "airliners", "cargo", "private", "helicopters",
					"airline" };
static const char *const show_name[] = { "everything", "military only", "airliners only", "cargo only",
					 "private and light", "helicopters only", "one airline" };

static struct cfg {
	double lat, lon;
	int have_home;
	char home_how[16];
	int source;
	char local_url[112];
	char lol_key[64];	/* adsb.lol API key (optional; feeders get one) */
	int radius;		/* nm */
	int zoom;
	char map[16];
	int labels;		/* 0 all, 1 selected, 2 off */
	int paths;		/* the same, for the paths flown */
	int colour;		/* 0 by altitude, 1 by kind */
	int ping;		/* radar ping: 0 off, 1 classic, 2 deep sonar, 3 submarine, 4 blip */
	int cache_mb;		/* map cache limit, 0: none */
	int ships;		/* AIS ships: 0 off, 1 moving only, 2 all */
	int aircraft;		/* 0: aircraft off (not fetched, not shown) */
	int max_ac;		/* aircraft table size (from the next start) */
	int clock;		/* CPU MHz, 150 or 200 (from the next start) */
	int show;		/* SHOW_ */
	char show_al[4];	/* SHOW_AIRLINE: its ICAO code */
	int refresh;		/* seconds, 0: by source */
	int metric;
	int rings;
	int view;		/* VIEW_MAP, VIEW_RADAR */
	int sweep;		/* radar: seconds a turn */
	char ssid[64], pass[64], country[4];
} cfg;

static void kv(const char *txt, const char *key, char *out, int max)
{
	size_t kl = strlen(key);
	const char *s = txt;
	out[0] = 0;
	while (s && *s) {
		while (*s == ' ' || *s == '\t')
			s++;
		if (!strncmp(s, key, kl) && (s[kl] == '=' || s[kl] == ' ')) {
			int n = 0;
			s += kl;
			while (*s == ' ' || *s == '=')
				s++;
			while (*s && *s != '\n' && *s != '\r' && n < max - 1)
				out[n++] = *s++;
			while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t'))
				n--;
			out[n] = 0;
			return;
		}
		s = strchr(s, '\n');
		if (s)
			s++;
	}
}

/* home until one is set: Gatwick (London Gatwick airport, a busy sky) */
#define DEF_LAT 51.1537
#define DEF_LON -0.1821
static int home_default;	/* home is still the Gatwick default: a Wi-Fi fix may replace it */

/* 1 if PICORADAR.CFG was there */
static int cfg_load(void)
{
	static char t[2048];
	char v[64];
	memset(&cfg, 0, sizeof(cfg));
	cfg.lat = DEF_LAT;
	cfg.lon = DEF_LON;
	cfg.have_home = 1;
	home_default = 1;
	snprintf(cfg.home_how, sizeof(cfg.home_how), "Gatwick");
	cfg.source = SRC_ADSBFI;	/* airplanes.live has been feeders only since August 2026 */
	cfg.radius = 50;
	cfg.zoom = 9;
	cfg.rings = 1;
	cfg.max_ac = 400;
	cfg.aircraft = 1;
	cfg.ships = 1;		/* ships on, moving only: the small request */
	cfg.cache_mb = 1000;
	cfg.clock = 150;
	cfg.sweep = 4;
	snprintf(cfg.map, sizeof(cfg.map), "OSM");
	if (plat_read_file(WIFI_PATH, t, sizeof(t)) > 0) {
		kv(t, "ssid", cfg.ssid, sizeof(cfg.ssid));
		kv(t, "password", cfg.pass, sizeof(cfg.pass));
		kv(t, "country", cfg.country, sizeof(cfg.country));
	}
	if (plat_read_file(CFG_PATH, t, sizeof(t)) <= 0)
		return 0;	/* no file: the defaults above, aircraft on */
	kv(t, "lat", v, sizeof(v));
	if (v[0]) {
		char w[32];
		kv(t, "lon", w, sizeof(w));
		if (w[0]) {
			cfg.lat = atof(v);
			cfg.lon = atof(w);
			cfg.have_home = 1;
			home_default = 0;
		}
	}
	if (!home_default)
		kv(t, "home_from", cfg.home_how, sizeof(cfg.home_how));
	kv(t, "local_url", cfg.local_url, sizeof(cfg.local_url));
	kv(t, "adsblol_key", cfg.lol_key, sizeof(cfg.lol_key));
	kv(t, "source", v, sizeof(v));
	for (int i = 0; i < SRC_COUNT; i++)
		if (!strcmp(v, src_key[i]))
			cfg.source = i;
	kv(t, "radius", v, sizeof(v));
	if (v[0])
		cfg.radius = atoi(v);
	if (cfg.radius < 5 || cfg.radius > 250)
		cfg.radius = 50;
	kv(t, "zoom", v, sizeof(v));
	if (v[0])
		cfg.zoom = atoi(v);
	if (cfg.zoom < ZOOM_MIN || cfg.zoom > ZOOM_MAX)
		cfg.zoom = 9;
	kv(t, "map", v, sizeof(v));
	if (v[0])
		snprintf(cfg.map, sizeof(cfg.map), "%s", v);
	kv(t, "labels", v, sizeof(v));
	for (int i = 0; i < 3; i++)
		if (!strcmp(v, label_name[i]))
			cfg.labels = i;
	kv(t, "paths", v, sizeof(v));
	for (int i = 0; i < 3; i++)
		if (!strcmp(v, label_name[i]))
			cfg.paths = i;
	kv(t, "aircraft", v, sizeof(v));
	if (!strcmp(v, "off"))
		cfg.aircraft = 0;
	kv(t, "ships", v, sizeof(v));
	if (v[0])	/* not in the file: the default (moving) */
		cfg.ships = !strcmp(v, "moving") ? 1 : !strcmp(v, "all") ? 2 : 0;
	kv(t, "cache_mb", v, sizeof(v));
	if (v[0])
		cfg.cache_mb = atoi(v) < 0 ? 0 : atoi(v);
	kv(t, "ping", v, sizeof(v));
	for (int i = 0; i < 5; i++)
		if (!strcmp(v, ping_name[i]))
			cfg.ping = i;
	kv(t, "max_aircraft", v, sizeof(v));
	if (atoi(v) >= 100 && atoi(v) <= AC_MAX_LIMIT)
		cfg.max_ac = atoi(v);
	kv(t, "cpu_mhz", v, sizeof(v));
	if (atoi(v) == 200)
		cfg.clock = 200;
	kv(t, "colour", v, sizeof(v));
	cfg.colour = !strcmp(v, "kind");
	kv(t, "show", v, sizeof(v));
	for (int i = 0; i < SHOW_COUNT; i++)
		if (!strcmp(v, show_key[i]))
			cfg.show = i;
	kv(t, "show_airline", v, sizeof(v));
	snprintf(cfg.show_al, sizeof(cfg.show_al), "%.3s", v);
	if (cfg.show == SHOW_AIRLINE && !cfg.show_al[0])
		cfg.show = SHOW_ALL;
	kv(t, "refresh", v, sizeof(v));
	cfg.refresh = atoi(v);
	kv(t, "units", v, sizeof(v));
	cfg.metric = !strcmp(v, "metric");
	kv(t, "rings", v, sizeof(v));
	if (!strcmp(v, "off"))
		cfg.rings = 0;
	kv(t, "view", v, sizeof(v));
	cfg.view = !strcmp(v, "radar") ? VIEW_RADAR : VIEW_MAP;
	kv(t, "sweep", v, sizeof(v));
	if (atoi(v) >= 2 && atoi(v) <= 10)
		cfg.sweep = atoi(v);
	/* Wi-Fi here wins over /config_ftp.conf */
	kv(t, "ssid", v, sizeof(v));
	if (v[0]) {
		snprintf(cfg.ssid, sizeof(cfg.ssid), "%s", v);
		kv(t, "password", cfg.pass, sizeof(cfg.pass));
	}
	kv(t, "country", v, sizeof(v));
	if (v[0])
		snprintf(cfg.country, sizeof(cfg.country), "%s", v);
	if (cfg.source == SRC_LOCAL && !cfg.local_url[0])
		cfg.source = SRC_ADSBFI;
	return 1;
}

/* Shift+H: home at the screen centre for now (not saved); H: back */
static int temp_home;
static double real_lat, real_lon;
static int real_have;
static char real_how[16];

static int cfg_dirty;
static uint32_t cfg_dirty_at;

static void cfg_save(void)
{
	static char t[1400];
	int n = 0;
	n += snprintf(t + n, sizeof(t) - n,
		      "# PicoRadar settings (the app rewrites this file)\n");
	if ((temp_home ? real_have : cfg.have_home) && !home_default)	/* the Gatwick default isn't saved */
		n += snprintf(t + n, sizeof(t) - n, "lat=%.5f\nlon=%.5f\nhome_from=%s\n",
			      temp_home ? real_lat : cfg.lat, temp_home ? real_lon : cfg.lon,
			      (temp_home ? real_how : cfg.home_how)[0] ? (temp_home ? real_how : cfg.home_how) : "manual");
	n += snprintf(t + n, sizeof(t) - n, "source=%s\n", src_key[cfg.source]);
	n += snprintf(t + n, sizeof(t) - n, "local_url=%s\n", cfg.local_url);
	if (cfg.lol_key[0])
		n += snprintf(t + n, sizeof(t) - n, "adsblol_key=%s\n", cfg.lol_key);
	n += snprintf(t + n, sizeof(t) - n, "radius=%d\nzoom=%d\nmap=%s\nlabels=%s\n",
		      cfg.radius, cfg.zoom, cfg.map, label_name[cfg.labels]);
	n += snprintf(t + n, sizeof(t) - n, "refresh=%d\nunits=%s\nrings=%s\n", cfg.refresh,
		      cfg.metric ? "metric" : "aviation", cfg.rings ? "on" : "off");
	n += snprintf(t + n, sizeof(t) - n, "view=%s\nsweep=%d\npaths=%s\n",
		      cfg.view == VIEW_RADAR ? "radar" : "map", cfg.sweep,
		      label_name[cfg.paths]);
	n += snprintf(t + n, sizeof(t) - n, "max_aircraft=%d\ncpu_mhz=%d\n", cfg.max_ac, cfg.clock);
	n += snprintf(t + n, sizeof(t) - n, "ping=%s\ncache_mb=%d\naircraft=%s\nships=%s\n", ping_name[cfg.ping], cfg.cache_mb,
		      cfg.aircraft ? "on" : "off",
		      cfg.ships == 1 ? "moving" : cfg.ships == 2 ? "all" : "off");
	n += snprintf(t + n, sizeof(t) - n, "colour=%s\nshow=%s\nshow_airline=%s\n",
		      cfg.colour ? "kind" : "altitude", show_key[cfg.show], cfg.show_al);
	n += snprintf(t + n, sizeof(t) - n,
		      "# Wi-Fi comes from /config_ftp.conf (ssid=, password=, country=)\n"
		      "# unless ssid= and password= are set here\n");
	plat_write_file(CFG_PATH, t, n);
	cfg_dirty = 0;
}

/* settings changed: written a few seconds later (several changes, one write) */
static void cfg_changed(void)
{
	cfg_dirty = 1;
	cfg_dirty_at = plat_ms();
}

/* ------------------------------------------------------------------ */
/* state */

enum { S_MAP, S_LIST, S_DETAIL, S_LOCATE, S_SETTINGS, S_HELP, S_SHIP };
static int screen = S_MAP;

static ac_table_t tab;
static adsb_parser_t parser;
static int *sorted, nsorted;		/* tab.max of them */
static uint32_t sel_hex;		/* 0: none */
static ship_table_t ships;
static ship_parser_t sparser;
static uint32_t sel_ship;		/* MMSI of the selected ship, 0: none */
static uint32_t ships_fetch, ships_ok;
static char ships_err[48];		/* why the last ship update failed, "" if it worked */
static int ships_got = -1;		/* ships in the last good update, -1: none yet */
static int follow;

static mapset_t maps[MAPS_MAX];
static int nmaps, cur_map = -1;

static double view_lat, view_lon;	/* screen centre */
static int dirty = 1;
static char toast[64];
static uint32_t toast_until;

/* network jobs: one at a time */
enum { J_NONE, J_AC, J_ROUTE, J_INFO, J_BEACON, J_IP, J_POSTCODE, J_TILE, J_SHIPS };
static struct { int z; long x, y; } tj;	/* the tile being fetched */
static char tile_err[48];
static uint32_t tile_err_at;
static int job = J_NONE;
static uint32_t ac_hold_until;	/* the source said "too many requests": wait */
static uint32_t last_fetch, last_ok, fetch_started;
static int fetch_fail;
static int ac_slow;		/* "too many requests" this session: wait 2^n times longer */
static int ac_fails;		/* failed aircraft updates in a row: each doubles the wait */
static uint32_t ac_last_req;	/* when the last aircraft request went out, forced or not */
static char last_err[48];
static char small[6144];
static int small_n;

/* route / aircraft details for the detail screen */
static struct {
	uint32_t hex;
	char cs[9];
	int route_state;	/* 0 not asked, 1 asking, 2 got, 3 none */
	int info_state;
	char from[64], to[64], airline[40];
	char mfr[32], model[40], owner[48], reg[12], country[32];
} det;

/* locating */
static int loc_state;		/* 0 idle, 1 scanning, 2 asking */
static char loc_msg[80];
static wifi_ap_t aps[24];
static int naps;
static int loc_menu;		/* 0 menu, 1 typing */
static char edit[40];
static int edit_n;

static int set_row;		/* settings screen */
static int list_top, list_sel;
static int list_ships;		/* the list shows ships, not aircraft */

static void say(const char *s)
{
	snprintf(toast, sizeof(toast), "%s", s);
	toast_until = plat_ms() + 2500;
	dirty = 1;
}

/* ------------------------------------------------------------------ */
/* units */

static void fmt_alt(char *b, int n, int32_t alt)
{
	if (alt == ALT_GROUND)
		snprintf(b, n, "ground");
	else if (alt == ALT_NONE)
		snprintf(b, n, "-");
	else if (cfg.metric)
		snprintf(b, n, "%d m", (int)lround(alt * 0.3048));
	else
		snprintf(b, n, "%d ft", (int)alt);
}

static void fmt_alt_short(char *b, int n, int32_t alt)
{
	if (alt == ALT_GROUND)
		snprintf(b, n, "GND");
	else if (alt == ALT_NONE)
		b[0] = 0;
	else if (cfg.metric)
		snprintf(b, n, "%dm", (int)lround(alt * 0.3048 / 10) * 10);
	else
		snprintf(b, n, "%03d", (int)((alt + 50) / 100));	/* hundreds of feet */
}

static void fmt_speed(char *b, int n, int kt)
{
	if (kt < 0)
		snprintf(b, n, "-");
	else if (cfg.metric)
		snprintf(b, n, "%d km/h", (int)lround(kt * 1.852));
	else
		snprintf(b, n, "%d kt", kt);
}

static void fmt_dist(char *b, int n, float nm)
{
	if (nm > 1e8f)
		snprintf(b, n, "-");
	else if (cfg.metric)
		snprintf(b, n, nm * 1.852f < 10 ? "%.1f km" : "%.0f km", nm * 1.852f);
	else
		snprintf(b, n, nm < 10 ? "%.1f nm" : "%.0f nm", nm);
}

static const char *ac_name(const ac_t *a)
{
	static char b[12];
	if (a->flight[0])
		return a->flight;
	if (a->reg[0])
		return a->reg;
	snprintf(b, sizeof(b), "%06lX", (unsigned long)(a->hex & 0xffffff));
	return b;
}

/* ------------------------------------------------------------------ */
/* the map view */

static void world_px(double lat, double lon, double *x, double *y)
{
	geo_to_px(lat, lon, cfg.zoom, x, y);
}

static void to_screen(double lat, double lon, int *sx, int *sy)
{
	double cx, cy, x, y;
	world_px(view_lat, view_lon, &cx, &cy);
	world_px(lat, lon, &x, &y);
	*sx = (int)lround(x - floor(cx)) + SCREEN_W / 2;
	*sy = (int)lround(y - floor(cy)) + SCREEN_H / 2;
}

static void pan(int dx, int dy)
{
	double cx, cy;
	world_px(view_lat, view_lon, &cx, &cy);
	geo_from_px(cx + dx, cy + dy, cfg.zoom, &view_lat, &view_lon);
	follow = 0;
	dirty = 1;
}

static ac_t *selected(void)
{
	return sel_hex ? adsb_find(&tab, sel_hex) : NULL;
}

static ship_t *sel_ship_p(void)
{
	return sel_ship && ships.s ? ships_find(&ships, sel_ship) : NULL;
}

static int ship_visible(const ship_t *s)
{
	return cfg.ships == 2 || (cfg.ships == 1 && ships_moving(s));
}

static uint16_t ship_colour(const ship_t *s)
{
	switch (ship_kind(s)) {
	case SK_CARGO: return RGB(90, 210, 90);
	case SK_TANKER: return RGB(235, 70, 70);
	case SK_PASSENGER: return RGB(70, 130, 255);
	case SK_FISHING: return RGB(255, 150, 110);
	case SK_SERVICE: return RGB(0, 215, 215);
	case SK_LEISURE: return RGB(235, 90, 235);
	case SK_FAST: return RGB(255, 230, 0);
	case SK_MILITARY: return RGB(160, 160, 120);
	default: return RGB(175, 175, 175);
	}
}

/* shown with the current "Show" choice? */
static int ac_visible(const ac_t *a)
{
	char code[4];
	int k;
	if (!cfg.aircraft)
		return 0;
	if (cfg.show == SHOW_ALL)
		return 1;
	if (cfg.show == SHOW_AIRLINE)
		return !strcmp(airline_code(a, code), cfg.show_al);
	k = ac_kind(a);
	switch (cfg.show) {
	case SHOW_MIL: return k == KIND_MILITARY;
	case SHOW_AIRLINERS: return k == KIND_AIRLINER || k == KIND_HEAVY;
	case SHOW_CARGO: return k == KIND_CARGO;
	case SHOW_PRIVATE: return k == KIND_PRIVATE || k == KIND_GLIDER;
	case SHOW_HELI: return k == KIND_HELI;
	}
	return 1;
}

/* the aircraft shown, nearest first */
static void rebuild_sorted(void)
{
	int n = adsb_sorted(&tab, sorted), j = 0;
	for (int i = 0; i < n; i++)
		if (ac_visible(&tab.ac[sorted[i]]))
			sorted[j++] = sorted[i];
	nsorted = j;
	if (sel_hex && selected() && !ac_visible(selected()))
		sel_hex = 0;
}

/* icons, nose up, as triangles (x0 y0 x1 y1 x2 y2) */
static const int8_t ic_jet[][6] = {		/* airliner */
	{ 0, -9, -2, 6, 2, 6 }, { 0, -3, -9, 2, 9, 2 }, { 0, -1, -2, 3, 2, 3 }, { 0, 4, -4, 8, 4, 8 },
};
static const int8_t ic_light[][6] = {		/* light aircraft: straight wings */
	{ 0, -7, -1, 6, 1, 6 }, { -8, -3, 8, -3, -8, 0 }, { 8, -3, 8, 0, -8, 0 }, { 0, 4, -3, 7, 3, 7 },
};
static const int8_t ic_glider[][6] = {		/* long thin wings */
	{ 0, -6, -1, 7, 1, 7 }, { -11, -1, 11, -1, 0, 1 }, { 0, 5, -3, 7, 3, 7 },
};
static const int8_t ic_mil[][6] = {		/* swept delta */
	{ 0, -9, -7, 5, 7, 5 }, { 0, 3, -3, 7, 3, 7 },
};

static void shape(const int8_t (*tris)[6], int n, int cx, int cy, int track, int k, uint16_t c)
{
	float s = sinf(track * 3.14159265f / 180.0f), co = cosf(track * 3.14159265f / 180.0f);
	for (int pass = 0; pass < 2; pass++) {
		static const int8_t off[5][2] = { {-1,0},{1,0},{0,-1},{0,1},{0,0} };
		for (int o = pass ? 4 : 0; o < (pass ? 5 : 4); o++)
			for (int t = 0; t < n; t++) {
				int p[6];
				for (int v = 0; v < 3; v++) {
					float x = tris[t][v * 2] * k / 4.0f, y = tris[t][v * 2 + 1] * k / 4.0f;
					p[v * 2] = cx + off[o][0] + (int)lroundf(x * co - y * s);
					p[v * 2 + 1] = cy + off[o][1] + (int)lroundf(x * s + y * co);
				}
				fb_tri(p[0], p[1], p[2], p[3], p[4], p[5], pass ? c : C_BLACK);
			}
	}
}

static void draw_icon(const ac_t *a, int cx, int cy, uint16_t c, int big)
{
	int kind = ac_kind(a), track = a->track, k = big ? 5 : 4;
	if (kind == KIND_HELI) {	/* a body and a rotor */
		int r = big ? 4 : 3, L = big ? 9 : 7;
		float s = sinf((track < 0 ? 0 : track + 45) * 3.14159265f / 180.0f);
		float co = cosf((track < 0 ? 0 : track + 45) * 3.14159265f / 180.0f);
		int dx = (int)lroundf(s * L), dy = (int)lroundf(co * L);
		fb_disc(cx, cy, r + 1, C_BLACK);
		for (int o = -1; o <= 1; o++) {
			fb_line(cx - dx + o, cy + dy, cx + dx + o, cy - dy, C_BLACK);
			fb_line(cx - dy + o, cy - dx, cx + dy + o, cy + dx, C_BLACK);
		}
		fb_disc(cx, cy, r, c);
		fb_line(cx - dx, cy + dy, cx + dx, cy - dy, c);
		fb_line(cx - dy, cy - dx, cx + dy, cy + dx, c);
		return;
	}
	if (track < 0 || kind == KIND_DRONE || kind == KIND_OTHER) {	/* no heading: a diamond */
		int r = big ? 5 : 4;
		fb_tri(cx, cy - r - 1, cx - r - 1, cy, cx + r + 1, cy, C_BLACK);
		fb_tri(cx, cy + r + 1, cx - r - 1, cy, cx + r + 1, cy, C_BLACK);
		fb_tri(cx, cy - r, cx - r, cy, cx + r, cy, c);
		fb_tri(cx, cy + r, cx - r, cy, cx + r, cy, c);
		return;
	}
	switch (kind) {
	case KIND_PRIVATE: shape(ic_light, 4, cx, cy, track, k - 1, c); break;
	case KIND_GLIDER: shape(ic_glider, 3, cx, cy, track, k - 1, c); break;
	case KIND_MILITARY: shape(ic_mil, 2, cx, cy, track, k, c); break;
	case KIND_HEAVY: shape(ic_jet, 4, cx, cy, track, k + 1, c); break;
	default: shape(ic_jet, 4, cx, cy, track, k, c); break;
	}
}

/* a ship: a hull pointing along its heading (or course); a dot when still */
static void draw_ship(const ship_t *s, int cx, int cy, uint16_t c, int big)
{
	static const int8_t hull[][6] = {
		{ 0, -8, -3, -2, 3, -2 }, { -3, -2, 3, -2, -3, 6 }, { 3, -2, 3, 6, -3, 6 },
	};
	/* under way, point along its course (where it is going, which its wake
	 * follows); heading (where the bow points) when slow or with no course */
	int dir = s->cog >= 0 && s->sog10 >= 20 ? s->cog : s->heading >= 0 ? s->heading : s->cog;
	/* the size says roughly how big it is: small craft, ships, the giants */
	int k = s->length >= 250 ? 6 : s->length >= 100 ? 5 : s->length > 0 && s->length < 25 ? 3 : 4;
	if (big && k < 5)
		k++;
	if (!ships_moving(s) || dir < 0) {
		fb_disc(cx, cy, k - 1, C_BLACK);
		fb_disc(cx, cy, k - 2, c);
		return;
	}
	shape(hull, 3, cx, cy, dir, k, c);
}

static uint16_t kind_colour(int k)
{
	switch (k) {
	case KIND_MILITARY: return RGB(255, 70, 70);
	case KIND_CARGO: return RGB(255, 160, 30);
	case KIND_PRIVATE: return RGB(80, 230, 90);
	case KIND_HELI: return RGB(0, 230, 255);
	case KIND_GLIDER: return RGB(200, 255, 120);
	case KIND_DRONE: case KIND_OTHER: return RGB(190, 170, 255);
	case KIND_HEAVY: return RGB(170, 200, 255);
	default: return C_WHITE;
	}
}

static uint16_t ac_colour(const ac_t *a)
{
	if (a->emergency)	/* flashes red and yellow when colouring by kind */
		return cfg.colour && (plat_ms() / 500) & 1 ? C_YELLOW : C_RED;
	return cfg.colour ? kind_colour(ac_kind(a)) : fb_alt_colour(a->alt);
}

/* label boxes already drawn (a simple declutter) */
static int16_t boxes[256][4];
static int nboxes;

static int box_free(int x, int y, int w, int h)
{
	for (int i = 0; i < nboxes; i++)
		if (x < boxes[i][0] + boxes[i][2] && boxes[i][0] < x + w &&
		    y < boxes[i][1] + boxes[i][3] && boxes[i][1] < y + h)
			return 0;
	return 1;
}

static void box_add(int x, int y, int w, int h)
{
	if (nboxes < 256) {
		boxes[nboxes][0] = (int16_t)x;
		boxes[nboxes][1] = (int16_t)y;
		boxes[nboxes][2] = (int16_t)w;
		boxes[nboxes][3] = (int16_t)h;
		nboxes++;
	}
}

static void draw_label(const ac_t *a, int x, int y, int force)
{
	char l2[16];
	const char *l1 = ac_name(a);
	int w, h = 22;
	fmt_alt_short(l2, sizeof(l2), a->alt);
	if (a->vrate > 300)
		strcat(l2, "^");
	else if (a->vrate < -300)
		strcat(l2, "v");
	w = fb_text_w(FONT_SMALL, l1);
	if (fb_text_w(FONT_SMALL, l2) > w)
		w = fb_text_w(FONT_SMALL, l2);
	x += 9;
	y -= 10;
	if (!force && !box_free(x, y, w + 2, h))
		return;
	box_add(x, y, w + 2, h);
	fb_text_halo(x, y + 9, FONT_SMALL, l1, C_WHITE, C_BLACK);
	fb_text_halo(x, y + 20, FONT_SMALL, l2, ac_colour(a), C_BLACK);
}

static double nm_per_px(void)
{
	double m = 156543.03392 * cos(view_lat * 3.14159265 / 180) / (double)(1u << cfg.zoom);
	return m / 1852.0;
}

/* range rings: a round distance apart, about 45 pixels or more; the radar
 * uses the same rule, so the rings match in both views */
static const double ring_steps[] = { 0.5, 1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000 };

static double ring_step(double npp, double unit)
{
	double step = ring_steps[0];
	for (unsigned i = 0; i < sizeof(ring_steps) / sizeof(ring_steps[0]); i++) {
		step = ring_steps[i];
		if (step * unit / npp >= 45)
			break;
	}
	return step;
}

static void draw_rings(void)
{
	double npp = nm_per_px(), unit = cfg.metric ? 1 / 1.852 : 1;	/* nm per unit */
	double step = ring_step(npp, unit);
	int hx, hy;
	char b[16];
	if (!cfg.have_home)
		return;
	to_screen(cfg.lat, cfg.lon, &hx, &hy);
	if (cfg.rings)
		for (int r = 1; r <= 6; r++) {
			int px = (int)lround(r * step * unit / npp);
			if (px > 700)
				break;
			fb_circle(hx, hy, px, RGB(230, 230, 230), 1);
			snprintf(b, sizeof(b), step < 1 ? "%.1f%s" : "%.0f%s", r * step, cfg.metric ? "km" : "nm");
			fb_text_halo(hx + 3, hy - px - 2, FONT_SMALL, b, RGB(230, 230, 230), C_BLACK);
		}
	/* home */
	fb_circle(hx, hy, 4, C_BLACK, 0);
	fb_circle(hx, hy, 3, temp_home ? C_ORANGE : C_RED, 0);
	fb_circle(hx, hy, 2, temp_home ? C_ORANGE : C_RED, 0);
	fb_pixel(hx, hy, C_WHITE);
}

/* the path flown: each leg in the colour of its altitude; the selected
 * one's is drawn thicker, with a dark edge */
static void draw_path(const ac_t *a, int sel)
{
	int px = 0, py = 0, x, y;
	if (!adsb_trail_n(a))
		return;
	for (int i = 0; i <= adsb_trail_n(a); i++) {
		double la, lo;
		int32_t alt;
		uint16_t c;
		if (i < adsb_trail_n(a)) {
			adsb_trail(a, i, &la, &lo, &alt);
		} else {
			la = a->lat;
			lo = a->lon;
			alt = a->alt;
		}
		to_screen(la, lo, &x, &y);
		if (i) {
			c = fb_alt_colour(alt);
			if (sel) {
				fb_line(px + 1, py, x + 1, y, C_BLACK);
				fb_line(px, py + 1, x, y + 1, c);
			}
			fb_line(px, py, x, y, c);
		}
		px = x;
		py = y;
	}
}

/* a ship's wake: its colour, darker toward the oldest end */
static void draw_wake(const ship_t *sh, int sel)
{
	int n = ships_trail_n(&ships, sh->mmsi), px = 0, py = 0, x, y;
	uint16_t c = ship_colour(sh);
	for (int i = 0; i <= n && n; i++) {
		float la, lo;
		if (i < n)
			ships_trail(&ships, sh->mmsi, i, &la, &lo);
		else
			la = sh->lat, lo = sh->lon;
		to_screen(la, lo, &x, &y);
		if (i) {
			if (sel)
				fb_line(px + 1, py + 1, x + 1, y + 1, C_BLACK);
			fb_line(px, py, x, y, c);
		}
		px = x;
		py = y;
	}
}

/* colours for the bars: normal, or phosphor green on the radar */
static uint16_t c_hi = C_YELLOW, c_txt = C_WHITE, c_dim = C_GREY;

static void draw_top_bar(void)
{
	char b[64], c[16];
	int bat = plat_battery(), x;
	uint32_t now = plat_ms();
	fb_shade(0, 0, SCREEN_W, TOP_H);
	x = fb_text(4, 13, FONT_BOLD, "PicoRadar", c_hi);
	switch (net_state()) {
	case NET_OFF: snprintf(b, sizeof(b), "Wi-Fi off"); break;
	case NET_NOCONF: snprintf(b, sizeof(b), "no Wi-Fi settings"); break;
	case NET_JOINING: snprintf(b, sizeof(b), "joining %s", cfg.ssid); break;
	case NET_BADAUTH: snprintf(b, sizeof(b), "Wi-Fi password?"); break;
	case NET_NONET: snprintf(b, sizeof(b), "%s not found", cfg.ssid); break;
	case NET_FAIL: snprintf(b, sizeof(b), "Wi-Fi failed"); break;
	default:
		if (!cfg.aircraft)
			snprintf(b, sizeof(b), "aircraft off");
		else if (fetch_fail && last_err[0])
			snprintf(b, sizeof(b), "%s", last_err);
		else if (cfg.view == VIEW_MAP && tile_err[0] && now - tile_err_at < 8000)
			snprintf(b, sizeof(b), "%s", tile_err);
		else if (!last_ok)
			snprintf(b, sizeof(b), "%s ...", src_name[cfg.source]);
		else
		if (cfg.show != SHOW_ALL)
			snprintf(b, sizeof(b), "%d/%d %s  %lus", nsorted, tab.n,
				 cfg.show == SHOW_AIRLINE ? cfg.show_al : show_key[cfg.show],
				 (unsigned long)((now - last_ok) / 1000));
		else
			snprintf(b, sizeof(b), "%d%s ac  %lus", tab.n, tab.dropped ? "+" : "",
				 (unsigned long)((now - last_ok) / 1000));
		if (cfg.ships && !(fetch_fail && last_err[0])) {	/* ships: how many, or "sh?" if failing */
			size_t l = strlen(b);
			if (ships_err[0])
				snprintf(b + l, sizeof(b) - l, "  sh?");
			else if (ships_got >= 0)
				snprintf(b + l, sizeof(b) - l, "  %d sh", ships.n);
		}
	}
	fb_text_fit(x + 8, 13, FONT_SMALL, b, (temp_home ? 224 - 12 - fb_text_w(FONT_SMALL, "TEMP") : 218) - x - 8, c_txt);
	{	/* the scale: centre to edge, the same in both views */
		double r = nm_per_px() * 134 * (cfg.metric ? 1.852 : 1);
		snprintf(c, sizeof(c), r < 10 ? "%.1f%s" : "%.0f%s", r, cfg.metric ? "km" : "nm");
	}
	fb_text(224, 13, FONT_SMALL, c, c_dim);
	if (temp_home)
		fb_text(224 - 6 - fb_text_w(FONT_SMALL, "TEMP"), 13, FONT_SMALL, "TEMP", C_ORANGE);
	if (bat >= 0) {
		snprintf(c, sizeof(c), "%d%%%s", bat & 0x7f, bat & 0x80 ? "+" : "");
		fb_text(SCREEN_W - 4 - fb_text_w(FONT_SMALL, c), 13, FONT_SMALL, c,
			(bat & 0x7f) < 15 ? C_RED : c_txt);
	}
	if (job != J_NONE || loc_state)
		fb_fill(SCREEN_W - 54, 6, 5, 5, (now / 300) & 1 ? C_GREEN : C_DGREY);
}

static void draw_bottom(void)
{
	ac_t *a = selected();
	const mapset_t *m = cur_map >= 0 && cfg.view == VIEW_MAP ? &maps[cur_map] : NULL;
	int y0 = SCREEN_H - (a ? 38 : 16);
	if (m && m->attrib[0]) {
		int w = fb_text_w(FONT_SMALL, m->attrib);
		fb_shade(SCREEN_W - w - 4, y0 - 12, w + 4, 12);
		fb_text(SCREEN_W - w - 2, y0 - 3, FONT_SMALL, m->attrib, c_dim);
	}
	fb_shade(0, y0, SCREEN_W, SCREEN_H - y0);
	if (!a) {
		fb_text(4, SCREEN_H - 4, FONT_SMALL,
			cfg.view == VIEW_RADAR ? "Arrows move  +/- range  H home  V map  ? help" :
			"Tab next  Enter info  V radar  L list  S set  ? help", c_dim);
		return;
	}
	char b[80], alt[16], spd[16], dist[16];
	int x = fb_text(4, y0 + 14, FONT_BOLD, ac_name(a), c_hi);
	{
		char code[4];
		const char *al = airline_name(airline_code(a, code));
		if (al)
			snprintf(b, sizeof(b), "%s  %s %s", al, a->type, a->reg);
		else
			snprintf(b, sizeof(b), "%s %s%s%s", a->type, a->reg, a->squawk[0] ? "  sq " : "",
				 a->squawk);
	}
	if (a->emergency)
		fb_text(SCREEN_W - 70, y0 + 14, FONT_BOLD, "EMERG", C_RED);
	fb_text_fit(x + 8, y0 + 14, FONT_TEXT, b, SCREEN_W - x - 80, c_txt);
	fmt_alt(alt, sizeof(alt), a->alt);
	fmt_speed(spd, sizeof(spd), a->gs);
	fmt_dist(dist, sizeof(dist), a->dist_nm);
	snprintf(b, sizeof(b), "%s  %s  %s %s%s", alt, spd, dist, a->has_pos ? geo_compass(a->brg) : "",
		 follow ? "  [follow]" : "");
	fb_text_fit(4, y0 + 32, FONT_TEXT, b, SCREEN_W - 8, cfg.view == VIEW_RADAR ? c_txt : fb_alt_colour(a->alt));
}

/* ------------------------------------------------------------------ */
/* the radar: a green phosphor screen with a sweeping beam.  Each aircraft
 * is painted as the beam passes its bearing, then fades over about two
 * turns; the last three paints stay as a fading track. */

#define RCX 160		/* the radar's centre on screen */
#define RCY 166
#define RR  134		/* its radius in pixels */
#define RAD_F 0.01745329f

/* the scope's range: the map's centre-to-edge distance at this zoom, so
 * map and radar always show the same area */
static double rrange(void)
{
	return nm_per_px() * RR;
}

static float sweep_last = -1;

/* phosphor: 0 (off) .. 255 (white hot) */
static uint16_t phos(int b)
{
	int r, g, bl;
	if (b <= 0)
		return RGB(0, 6, 0);
	if (b > 255)
		b = 255;
	g = 6 + b * 249 / 255;
	r = b > 190 ? (b - 190) * 3 : 0;
	bl = b > 190 ? (b - 190) * 2 : b / 10;
	return RGB(r > 255 ? 255 : r, g, bl);
}

/* the scope's centre: the same place as the map's (arrows move it, H
 * brings it home, F follows the selected aircraft) */
static void radar_centre(double *la, double *lo)
{
	*la = view_lat;
	*lo = view_lon;
}

/* the arrows: move the centre a quarter of the range */
static void radar_pan(int dx, int dy)
{
	double step = rrange() / 4.0 / 60.0;	/* degrees of latitude */
	view_lat -= dy * step;
	view_lon += dx * step / cos(view_lat * 0.0174532925);
	if (view_lat > 85)
		view_lat = 85;
	if (view_lat < -85)
		view_lat = -85;
	follow = 0;
	sweep_last = -1;
	dirty = 1;
}

/* position on the scope; 0 if beyond its edge */
static int radar_xy(double lat, double lon, int *x, int *y)
{
	double cla, clo, dn, de, k;
	radar_centre(&cla, &clo);
	dn = (lat - cla) * 60.0;
	de = (lon - clo) * 60.0 * cos(cla * 0.0174532925);
	k = RR / rrange();
	*x = RCX + (int)lround(de * k);
	*y = RCY - (int)lround(dn * k);
	return dn * dn + de * de <= rrange() * rrange() * 1.02;
}

/* where it should be now, from its last report, speed and track */
static void dead_reckon(const ac_t *a, uint32_t now, double *lat, double *lon)
{
	double t = last_ok ? (now - last_ok) / 3600000.0 : 0, d;
	*lat = a->lat;
	*lon = a->lon;
	if (a->gs <= 0 || a->track < 0 || a->alt == ALT_GROUND)
		return;
	if (t > 30.0 / 3600)
		t = 30.0 / 3600;
	d = a->gs * t;		/* nm */
	*lat += d * cos(a->track * 0.0174532925) / 60.0;
	*lon += d * sin(a->track * 0.0174532925) / 60.0 / cos(*lat * 0.0174532925);
}

/* the beam moved from a0 to a1 (degrees): paint what it passed */
static void radar_paint(float a0, float a1, uint32_t now)
{
	double cla, clo;
	int pinged = 0;
	radar_centre(&cla, &clo);
	for (int i = 0; i < tab.n; i++) {
		ac_t *a = &tab.ac[i];
		double la, lo;
		float b, d0;
		if (!a->has_pos)
			continue;
		dead_reckon(a, now, &la, &lo);
		b = (float)geo_bearing(cla, clo, la, lo);
		d0 = b - a0;
		while (d0 < 0)
			d0 += 360;
		while (d0 >= 360)
			d0 -= 360;
		if (d0 > a1 - a0 + (a1 < a0 ? 360 : 0))
			continue;
		if (a->pn) {
			memmove(a->plat + 1, a->plat, sizeof(float) * 2);
			memmove(a->plon + 1, a->plon, sizeof(float) * 2);
			memmove(a->pms + 1, a->pms, sizeof(uint32_t) * 2);
		}
		a->plat[0] = (float)la;
		a->plon[0] = (float)lo;
		a->pms[0] = now;
		if (a->pn < 3)
			a->pn++;
		/* the ping, as the blip lights: it cuts off one still sounding
		 * (one ping a frame, however many the beam passed) */
		if (cfg.ping && ac_visible(a) && !pinged) {
			int x, y;
			if (radar_xy(la, lo, &x, &y)) {
				plat_ping(cfg.ping);
				pinged = 1;
			}
		}
	}
	/* ships: slow enough that where they were is where they are */
	for (int i = 0; cfg.ships && ships.s && i < ships.n; i++) {
		ship_t *sh = &ships.s[i];
		float b = (float)geo_bearing(cla, clo, sh->lat, sh->lon), d0 = b - a0;
		while (d0 < 0)
			d0 += 360;
		while (d0 >= 360)
			d0 -= 360;
		if (d0 > a1 - a0 + (a1 < a0 ? 360 : 0))
			continue;
		if (sh->pn) {
			memmove(sh->plat + 1, sh->plat, sizeof(float) * 2);
			memmove(sh->plon + 1, sh->plon, sizeof(float) * 2);
			memmove(sh->pms + 1, sh->pms, sizeof(uint32_t) * 2);
		}
		sh->plat[0] = sh->lat;
		sh->plon[0] = sh->lon;
		sh->pms[0] = now;
		if (sh->pn < 3)
			sh->pn++;
		if (cfg.ping && ship_visible(sh) && !pinged) {
			int x, y;
			if (radar_xy(sh->lat, sh->lon, &x, &y)) {
				plat_ping(cfg.ping);
				pinged = 1;
			}
		}
	}
}

static int glow(uint32_t age, uint32_t turn)
{
	/* bright as the beam passes, then a slow phosphor fade over 2 turns */
	float f = 1.0f - (float)age / (turn * 2.2f);
	if (f <= 0)
		return 0;
	return (int)(255 * f * f);
}

static void radar_scale(void)
{
	double unit = cfg.metric ? 1 / 1.852 : 1, range = rrange(), step = ring_step(nm_per_px(), unit);
	char b[12];
	for (int r = 1; r * step * unit < range * 0.98; r++) {
		int px = (int)lround(r * step * unit / range * RR);
		fb_circle(RCX, RCY, px, phos(55), 1);
		snprintf(b, sizeof(b), step < 1 ? "%.1f" : "%.0f", r * step);
		fb_text(RCX + (int)lroundf(0.707f * px) + 2, RCY + (int)lroundf(0.707f * px) + 10, FONT_SMALL, b,
			phos(70));
	}
	fb_circle(RCX, RCY, RR, phos(120), 0);	/* the edge */
	fb_hline(RCX - RR, RCY, 2 * RR + 1, phos(35));
	fb_vline(RCX, RCY - RR, 2 * RR + 1, phos(35));
	for (int d = 0; d < 360; d += 5) {
		float s = sinf(d * RAD_F), c = cosf(d * RAD_F);
		int len = d % 30 == 0 ? 8 : d % 10 == 0 ? 5 : 2;
		fb_line(RCX + (int)lroundf(s * RR), RCY - (int)lroundf(c * RR),
			RCX + (int)lroundf(s * (RR - len)), RCY - (int)lroundf(c * (RR - len)), phos(120));
		if (d % 30 == 0) {
			int x = RCX + (int)lroundf(s * (RR - 17)), y = RCY - (int)lroundf(c * (RR - 17));
			if (d % 90 == 0)
				snprintf(b, sizeof(b), "%c", "NESW"[d / 90]);
			else
				snprintf(b, sizeof(b), "%02d", d / 10);
			fb_text(x - fb_text_w(FONT_SMALL, b) / 2, y + 4, FONT_SMALL, b, phos(110));
		}
	}
}

static void draw_radar(void)
{
	uint32_t now = plat_ms(), turn = (uint32_t)cfg.sweep * 1000;
	float ang = (float)(now % turn) * 360.0f / (float)turn;
	ac_t *sel = selected();

	if (follow && sel && sel->has_pos) {
		view_lat = sel->lat;
		view_lon = sel->lon;
	}
	if (sweep_last < 0)
		sweep_last = ang;
	if (ang != sweep_last)
		radar_paint(sweep_last, ang, now);
	sweep_last = ang;

	fb_clear(phos(0));
	/* the afterglow behind the beam: a fan of fading wedges */
	for (int i = 29; i >= 0; i--) {
		float a0 = (ang - (i + 1) * 2.5f) * RAD_F, a1 = (ang - i * 2.5f + 0.4f) * RAD_F;
		float f = 1.0f - i / 30.0f;
		fb_tri(RCX, RCY, RCX + (int)lroundf(sinf(a0) * RR), RCY - (int)lroundf(cosf(a0) * RR),
		       RCX + (int)lroundf(sinf(a1) * RR), RCY - (int)lroundf(cosf(a1) * RR),
		       phos((int)(70 * f * f)));
	}
	radar_scale();

	/* paths flown: faint phosphor, brighter for the selected one */
	for (int i = 0; i < tab.n && cfg.paths != 2; i++) {
		ac_t *a = &tab.ac[i];
		int px = 0, py = 0, x, y, on = 0;
		uint16_t c;
		if (!adsb_trail_n(a) || (cfg.paths == 1 && a != sel) || !ac_visible(a))
			continue;
		c = phos(a == sel ? 110 : 45);
		for (int k = 0; k <= adsb_trail_n(a); k++) {
			double la, lo;
			int32_t al;
			if (k < adsb_trail_n(a))
				adsb_trail(a, k, &la, &lo, &al);
			else if (a->pn) {
				la = a->plat[0];
				lo = a->plon[0];
			} else {
				break;
			}
			int in = radar_xy(la, lo, &x, &y);
			if (on && in)
				fb_line(px, py, x, y, c);
			on = in;
			px = x;
			py = y;
		}
	}

	/* echoes: older paints first, small and dim; the newest bright */
	nboxes = 0;
	for (int i = 0; i < tab.n; i++) {
		ac_t *a = &tab.ac[i];
		if (!ac_visible(a))
			continue;
		for (int p = a->pn - 1; p >= 0; p--) {
			int x, y, g = glow(now - a->pms[p], turn);
			if (p > 0)
				g = g * (p == 1 ? 5 : 3) / 10;
			if (g < 8 || !radar_xy(a->plat[p], a->plon[p], &x, &y))
				continue;
			if (p == 0 && now - a->pms[0] < 250)	/* the flare as the beam hits */
				fb_disc(x, y, 5, phos(g / 2));
			fb_disc(x, y, p == 0 ? 3 : 2, a->emergency && p == 0 ? RGB(255, 60, 40) : phos(g));
			if (p == 0)
				fb_pixel(x, y, phos(g + 60));
		}
	}
	/* ships: square blips, so they read apart from aircraft */
	for (int i = 0; cfg.ships && ships.s && i < ships.n; i++) {
		ship_t *sh = &ships.s[i];
		int x, y, g;
		if (!sh->pn || !ship_visible(sh))
			continue;
		g = glow(now - sh->pms[0], turn);
		if (g < 8 || !radar_xy(sh->plat[0], sh->plon[0], &x, &y))
			continue;
		if (now - sh->pms[0] < 250)
			fb_fill(x - 4, y - 4, 9, 9, phos(g / 2));
		fb_fill(x - 2, y - 2, 5, 5, phos(g));
		if (cfg.labels == 0 && g >= 60 && cfg.zoom >= 11 && sh->name[0] && box_free(x + 6, y - 9, 60, 11)) {
			box_add(x + 6, y - 9, 60, 11);
			fb_text(x + 6, y, FONT_SMALL, sh->name, phos(g * 3 / 4));
		}
	}
	/* labels with their echo */
	for (int k = 0; k < nsorted && cfg.labels != 2; k++) {
		ac_t *a = &tab.ac[sorted[k]];
		int x, y, g;
		char l2[16];
		if (!a->pn || (cfg.labels == 1 && a != sel))
			continue;
		g = glow(now - a->pms[0], turn);
		if (a == sel && g < 150)
			g = 150;
		if (g < 60 || !radar_xy(a->plat[0], a->plon[0], &x, &y))
			continue;
		fmt_alt_short(l2, sizeof(l2), a->alt);
		{
			int w = fb_text_w(FONT_SMALL, ac_name(a));
			x = x + 6 + w > SCREEN_W - 2 ? x - 6 - w : x + 6;	/* flip at the edge */
		}
		y -= 2;
		if (!box_free(x, y - 9, 60, 20) && a != sel)
			continue;
		box_add(x, y - 9, 60, 20);
		fb_text(x, y, FONT_SMALL, ac_name(a), phos(g));
		fb_text(x, y + 11, FONT_SMALL, l2, phos(g * 3 / 4));
	}
	/* the selected ship: a diamond that stays lit */
	{
		ship_t *ss = sel_ship_p();
		int x, y;
		if (ss && ss->pn && radar_xy(ss->plat[0], ss->plon[0], &x, &y)) {
			fb_line(x, y - 9, x + 9, y, phos(230));
			fb_line(x + 9, y, x, y + 9, phos(230));
			fb_line(x, y + 9, x - 9, y, phos(230));
			fb_line(x - 9, y, x, y - 9, phos(230));
			fb_text(x + 12, y + 4, FONT_SMALL, ss->name[0] ? ss->name : "ship", phos(230));
		}
	}
	/* the selected one: a box that stays lit */
	if (sel && sel->pn) {
		int x, y;
		if (radar_xy(sel->plat[0], sel->plon[0], &x, &y)) {
			fb_rect(x - 7, y - 7, 15, 15, phos(230));
			fb_rect(x - 8, y - 8, 17, 17, phos(90));
		}
	}
	/* the centre, and home wherever it is on the scope */
	fb_pixel(RCX, RCY, phos(160));
	if (cfg.have_home) {
		int hx, hy;
		if (radar_xy(cfg.lat, cfg.lon, &hx, &hy)) {
			fb_circle(hx, hy, 3, temp_home ? RGB(255, 170, 40) : phos(200), 0);
			fb_pixel(hx, hy, phos(255));
		}
	}
	/* the beam itself */
	{
		float s = sinf(ang * RAD_F), c = cosf(ang * RAD_F);
		int ex = RCX + (int)lroundf(s * RR), ey = RCY - (int)lroundf(c * RR);
		fb_line(RCX + 1, RCY, ex + 1, ey, phos(150));
		fb_line(RCX, RCY + 1, ex, ey + 1, phos(150));
		fb_line(RCX, RCY, ex, ey, phos(255));
	}
	c_hi = phos(255);
	c_txt = phos(200);
	c_dim = phos(110);
	draw_top_bar();
	draw_bottom();
}

static void draw_map(void)
{
	double cx, cy;
	ac_t *sel = selected();
	if (cfg.view == VIEW_RADAR) {
		draw_radar();
		return;
	}
	c_hi = C_YELLOW;
	c_txt = C_WHITE;
	c_dim = C_GREY;
	if (follow && sel && sel->has_pos) {
		view_lat = sel->lat;
		view_lon = sel->lon;
	}
	world_px(view_lat, view_lon, &cx, &cy);
	{
		/* the map picture is kept in PSRAM: redraws for new aircraft
		 * positions copy it back instead of reading the tiles again */
		static struct { int map, z; long x, y; unsigned gen; int valid; } kept;
		long x = (long)floor(cx), y = (long)floor(cy);
		int have_x = plat_xram_size() >= XRAM_MAP + sizeof(fb);
		if (have_x && kept.valid && kept.map == cur_map && kept.z == cfg.zoom && kept.x == x &&
		    kept.y == y && kept.gen == maps_generation()) {
			plat_xram_read(XRAM_MAP, fb, sizeof(fb));
		} else {
			maps_draw(cur_map >= 0 ? &maps[cur_map] : NULL, cfg.zoom, x, y);
			if (have_x) {
				plat_xram_write(XRAM_MAP, fb, sizeof(fb));
				kept.map = cur_map;
				kept.z = cfg.zoom;
				kept.x = x;
				kept.y = y;
				kept.gen = maps_generation();
				kept.valid = 1;
			}
		}
	}
	draw_rings();
	nboxes = 0;
	for (int i = 0; i < tab.n && cfg.paths == 0; i++) {
		ac_t *a = &tab.ac[i];
		if (a->has_pos && a != sel && ac_visible(a))
			draw_path(a, 0);
	}
	if (sel && sel->has_pos && cfg.paths != 2)
		draw_path(sel, 1);
	/* ships under the aircraft */
	if (cfg.ships && ships.s) {
		ship_t *ss = sel_ship_p();
		/* wakes, with the same Paths setting as aircraft */
		for (int i = 0; i < ships.n && cfg.paths == 0; i++)
			if (ship_visible(&ships.s[i]) && &ships.s[i] != ss)
				draw_wake(&ships.s[i], 0);
		if (ss && cfg.paths != 2)
			draw_wake(ss, 1);
		for (int i = 0; i < ships.n; i++) {
			ship_t *sh = &ships.s[i];
			int x, y;
			if (!ship_visible(sh) || sh == ss)
				continue;
			to_screen(sh->lat, sh->lon, &x, &y);
			if (x < -10 || y < -10 || x > SCREEN_W + 10 || y > SCREEN_H + 10)
				continue;
			draw_ship(sh, x, y, ship_colour(sh), 0);
			if (cfg.labels == 0 && cfg.zoom >= 11 && sh->name[0] && box_free(x + 6, y - 5, 60, 11)) {
				box_add(x + 6, y - 5, 60, 11);
				fb_text_halo(x + 6, y + 4, FONT_SMALL, sh->name, ship_colour(sh), C_BLACK);
			}
		}
		if (ss) {
			int x, y;
			to_screen(ss->lat, ss->lon, &x, &y);
			fb_rect(x - 10, y - 10, 21, 21, C_BLACK);
			fb_rect(x - 9, y - 9, 19, 19, C_YELLOW);
			draw_ship(ss, x, y, ship_colour(ss), 1);
			if (cfg.labels != 2)
				fb_text_halo(x + 13, y + 4, FONT_SMALL, ss->name[0] ? ss->name : "ship", C_WHITE, C_BLACK);
		}
	}
	/* farthest first, so the nearest are drawn on top */
	for (int k = nsorted - 1; k >= 0; k--) {
		ac_t *a = &tab.ac[sorted[k]];
		int x, y;
		if (!a->has_pos || a == sel)
			continue;
		to_screen(a->lat, a->lon, &x, &y);
		if (x < -10 || y < -10 || x > SCREEN_W + 10 || y > SCREEN_H + 10)
			continue;
		draw_icon(a, x, y, ac_colour(a), 0);
	}
	if (sel && sel->has_pos) {
		int x, y;
		to_screen(sel->lat, sel->lon, &x, &y);
		fb_circle(x, y, 13, C_BLACK, 0);
		fb_circle(x, y, 12, C_YELLOW, 0);
		draw_icon(sel, x, y, ac_colour(sel), 1);
		if (cfg.labels != 2)
			draw_label(sel, x + 4, y, 1);
	}
	/* labels, nearest first */
	if (cfg.labels == 0)
		for (int k = 0; k < nsorted; k++) {
			ac_t *a = &tab.ac[sorted[k]];
			int x, y;
			if (!a->has_pos || a == sel)
				continue;
			to_screen(a->lat, a->lon, &x, &y);
			if (x < 0 || y < TOP_H || x > SCREEN_W || y > SCREEN_H)
				continue;
			draw_label(a, x, y, 0);
		}
	draw_top_bar();
	draw_bottom();
}

/* ------------------------------------------------------------------ */
/* list, detail, help, settings, locate */

static void page_head(const char *title)
{
	fb_clear(C_BAR);
	fb_fill(0, 0, SCREEN_W, TOP_H + 4, RGB(30, 44, 70));
	fb_text(6, 16, FONT_BOLD, title, C_YELLOW);
}

/* the ships shown, nearest first: their indexes into ships.s */
static int ships_sorted(int *idx)
{
	int n = 0;
	if (!cfg.ships || !ships.s)
		return 0;
	for (int i = 0; i < ships.n; i++)
		if (ship_visible(&ships.s[i]))
			idx[n++] = i;
	for (int i = 1; i < n; i++) {	/* small: insertion sort */
		int v = idx[i], j = i - 1;
		while (j >= 0 && ships.s[idx[j]].dist_nm > ships.s[v].dist_nm) {
			idx[j + 1] = idx[j];
			j--;
		}
		idx[j + 1] = v;
	}
	return n;
}

static void draw_ship_list(void)
{
	static int idx[SHIPS_MAX];
	char b[32];
	const int row_h = 15, y0 = 42, rows = (SCREEN_H - y0 - 16) / row_h;
	int n = ships_sorted(idx);
	snprintf(b, sizeof(b), "Ships (%d)", n);
	page_head(b);
	if (!cfg.ships) {
		fb_text(8, 70, FONT_TEXT, "Ships are off: W switches them on.", C_WHITE);
		fb_text(4, SCREEN_H - 4, FONT_SMALL, "W: ships on  Tab: aircraft  Esc: back", C_GREY);
		return;
	}
	fb_text(4, 36, FONT_SMALL, "Name", C_GREY);
	fb_text(130, 36, FONT_SMALL, "Type", C_GREY);
	fb_text(206, 36, FONT_SMALL, "Speed", C_GREY);
	fb_text(254, 36, FONT_SMALL, "Dist", C_GREY);
	if (list_sel >= n)
		list_sel = n - 1;
	if (list_sel < 0)
		list_sel = 0;
	if (list_sel < list_top)
		list_top = list_sel;
	if (list_sel >= list_top + rows)
		list_top = list_sel - rows + 1;
	for (int r = 0; r < rows && list_top + r < n; r++) {
		ship_t *sh = &ships.s[idx[list_top + r]];
		int y = y0 + r * row_h;
		char spd[16], dist[16];
		if (list_top + r == list_sel)
			fb_fill(0, y, SCREEN_W, row_h, RGB(50, 70, 110));
		if (sh->sog10 < 0)
			snprintf(spd, sizeof(spd), "-");
		else if (sh->sog10 < 5)
			snprintf(spd, sizeof(spd), "%s", sh->nav == 5 ? "moored" : sh->nav == 1 ? "anchor" : "still");
		else if (cfg.metric)
			snprintf(spd, sizeof(spd), "%.0f km/h", sh->sog10 * 0.1852);
		else
			snprintf(spd, sizeof(spd), "%.1f kt", sh->sog10 / 10.0);
		fmt_dist(dist, sizeof(dist), sh->dist_nm);
		fb_text_fit(4, y + 11, FONT_SMALL, sh->name[0] ? sh->name : "(no name)", 122, C_WHITE);
		fb_text_fit(130, y + 11, FONT_SMALL, ship_type_name(sh->type), 72, ship_colour(sh));
		fb_text(206, y + 11, FONT_SMALL, spd, C_WHITE);
		fb_text(254, y + 11, FONT_SMALL, dist, C_WHITE);
		fb_text(298, y + 11, FONT_SMALL, geo_compass(sh->brg), C_GREY);
	}
	if (!n)
		fb_text(8, 70, FONT_TEXT, ships_err[0] ? ships_err : ships_got < 0 ? "Waiting for ships..." :
			"No ships in range.", C_WHITE);
	fb_text(4, SCREEN_H - 4, FONT_SMALL, "Enter: info  M: on map  Tab: aircraft  Esc: back", C_GREY);
}

static void draw_list(void)
{
	char b[24];
	const int row_h = 15, y0 = 42, rows = (SCREEN_H - y0 - 16) / row_h;
	if (list_ships) {
		draw_ship_list();
		return;
	}
	snprintf(b, sizeof(b), "Aircraft (%d)", nsorted);
	page_head(b);
	if (!cfg.aircraft) {
		fb_text(8, 70, FONT_TEXT, "Aircraft are off: Q switches them on.", C_WHITE);
		fb_text(4, SCREEN_H - 4, FONT_SMALL, "Q: aircraft on  Tab: ships  Esc: back", C_GREY);
		return;
	}
	fb_text(4, 36, FONT_SMALL, "Callsign", C_GREY);
	fb_text(76, 36, FONT_SMALL, "Type", C_GREY);
	fb_text(118, 36, FONT_SMALL, "Alt", C_GREY);
	fb_text(176, 36, FONT_SMALL, "Speed", C_GREY);
	fb_text(236, 36, FONT_SMALL, "Dist", C_GREY);
	if (list_sel >= nsorted)
		list_sel = nsorted - 1;
	if (list_sel < 0)
		list_sel = 0;
	if (list_sel < list_top)
		list_top = list_sel;
	if (list_sel >= list_top + rows)
		list_top = list_sel - rows + 1;
	for (int r = 0; r < rows && list_top + r < nsorted; r++) {
		ac_t *a = &tab.ac[sorted[list_top + r]];
		int y = y0 + r * row_h;
		char alt[16], spd[16], dist[16];
		uint16_t c = ac_colour(a);
		if (list_top + r == list_sel)
			fb_fill(0, y, SCREEN_W, row_h, RGB(50, 70, 110));
		fmt_alt(alt, sizeof(alt), a->alt);
		fmt_speed(spd, sizeof(spd), a->gs);
		fmt_dist(dist, sizeof(dist), a->dist_nm);
		fb_text_fit(4, y + 11, FONT_SMALL, ac_name(a), 70, C_WHITE);
		fb_text(76, y + 11, FONT_SMALL, a->type, C_WHITE);
		fb_text(118, y + 11, FONT_SMALL, alt, c);
		fb_text(176, y + 11, FONT_SMALL, spd, C_WHITE);
		fb_text(236, y + 11, FONT_SMALL, dist, C_WHITE);
		if (a->has_pos && a->dist_nm < 1e8f)
			fb_text(290, y + 11, FONT_SMALL, geo_compass(a->brg), C_GREY);
	}
	fb_text(4, SCREEN_H - 4, FONT_SMALL, "Enter: info  M: on map  Tab: ships  Esc: back", C_GREY);
}

static int field(int y, const char *name, const char *val, uint16_t c)
{
	fb_text(6, y, FONT_SMALLL, name, C_GREY);
	fb_text_fit(96, y, FONT_SMALLL, val, SCREEN_W - 100, c);
	return y + 17;
}

static void draw_detail(void)
{
	ac_t *a = selected();
	char b[96], c[32];
	int y;
	page_head("Aircraft");
	if (!a) {
		fb_text(6, 60, FONT_TEXT, "No longer in range.", C_WHITE);
		return;
	}
	fb_text(6, 52, FONT_TITLEL, ac_name(a), C_YELLOW);
	{
		char code[4];
		const char *al = det.airline[0] ? det.airline : airline_name(airline_code(a, code));
		if (al)
			fb_text_fit(150, 44, FONT_SMALLL, al, SCREEN_W - 154, C_WHITE);
		fb_text_fit(150, 60, FONT_SMALL, kind_name(ac_kind(a)), SCREEN_W - 154, kind_colour(ac_kind(a)));
	}
	y = 76;
	/* route */
	if (det.route_state == 2) {
		y = field(y, "From", det.from, C_WHITE);
		y = field(y, "To", det.to, C_WHITE);
	} else {
		y = field(y, "Route", det.route_state == 1 ? "looking up..." :
				  !a->flight[0] ? "no callsign" : "not known", C_GREY);
	}
	y += 4;
	snprintf(b, sizeof(b), "%s", det.model[0] ? det.model : a->type);
	if (det.mfr[0] && det.model[0] && !strstr(det.model, det.mfr)) {
		snprintf(c, sizeof(c), "%s", det.mfr);
		snprintf(b, sizeof(b), "%s %s", c, det.model);
	}
	y = field(y, "Aircraft", b[0] ? b : "-", C_WHITE);
	snprintf(b, sizeof(b), "%s%s%s", det.reg[0] ? det.reg : a->reg,
		 det.country[0] ? "  " : "", det.country);
	y = field(y, "Reg", b[0] ? b : "-", C_WHITE);
	y = field(y, "Owner", det.owner[0] ? det.owner : "-", C_WHITE);
	y += 4;
	fmt_alt(b, sizeof(b), a->alt);
	if (a->vrate)
		snprintf(b + strlen(b), sizeof(b) - strlen(b), "  %+d %s", cfg.metric ? (int)lround(a->vrate * 0.00508) : a->vrate,
			 cfg.metric ? "m/s" : "ft/min");
	y = field(y, "Altitude", b, fb_alt_colour(a->alt));
	fmt_speed(b, sizeof(b), a->gs);
	if (a->track >= 0)
		snprintf(b + strlen(b), sizeof(b) - strlen(b), "  track %d\xc2\xb0", a->track);
	y = field(y, "Speed", b, C_WHITE);
	fmt_dist(c, sizeof(c), a->dist_nm);
	snprintf(b, sizeof(b), "%s  %s (%d\xc2\xb0)", c, a->has_pos ? geo_compass(a->brg) : "", (int)a->brg);
	y = field(y, "From home", a->has_pos ? b : "-", C_WHITE);
	if (a->has_pos)
		snprintf(b, sizeof(b), "%.4f, %.4f", a->lat, a->lon);
	y = field(y, "Position", a->has_pos ? b : "-", C_WHITE);
	snprintf(b, sizeof(b), "%s  hex %06lX  cat %s%s", a->squawk[0] ? a->squawk : "-",
		 (unsigned long)(a->hex & 0xffffff), a->cat[0] ? a->cat : "-", a->military ? "  military" : "");
	y = field(y, "Squawk", b, a->emergency ? C_RED : C_WHITE);
	fb_text(4, SCREEN_H - 4, FONT_SMALL, "F: follow on map  Tab: next  Esc: back", C_GREY);
	fb_text(4, SCREEN_H - 18, FONT_SMALL, "Route and details: adsbdb.com", C_DGREY);
}

static void draw_ship_page(void)
{
	ship_t *sh = sel_ship_p();
	char b[96], c[32];
	int y;
	page_head("Ship");
	if (!sh) {
		fb_text(6, 60, FONT_TEXT, "No longer in range.", C_WHITE);
		return;
	}
	fb_text_fit(6, 52, FONT_TITLEL, sh->name[0] ? sh->name : "(no name yet)", SCREEN_W - 12, C_YELLOW);
	y = 76;
	snprintf(b, sizeof(b), "%s", ship_type_name(sh->type));
	if (sh->type)
		snprintf(b + strlen(b), sizeof(b) - strlen(b), "  (AIS %d)", sh->type);
	y = field(y, "Type", b, ship_colour(sh));
	y = field(y, "Status", ship_nav_name(sh->nav)[0] ? ship_nav_name(sh->nav) : "-", C_WHITE);
	y = field(y, "Bound for", sh->dest[0] ? sh->dest : "-", C_WHITE);
	y = field(y, "ETA", sh->eta[0] ? sh->eta : "-", C_WHITE);
	y += 4;
	if (sh->sog10 >= 0) {
		if (cfg.metric)
			snprintf(b, sizeof(b), "%.1f km/h", sh->sog10 * 0.1852);
		else
			snprintf(b, sizeof(b), "%.1f kt", sh->sog10 / 10.0);
	} else {
		snprintf(b, sizeof(b), "-");
	}
	if (sh->cog >= 0)
		snprintf(b + strlen(b), sizeof(b) - strlen(b), "  course %d\xc2\xb0", sh->cog);
	if (sh->heading >= 0)
		snprintf(b + strlen(b), sizeof(b) - strlen(b), "  heading %d\xc2\xb0", sh->heading);
	y = field(y, "Speed", b, C_WHITE);
	if (sh->length > 0)
		snprintf(b, sizeof(b), "%d m  (%s)", sh->length, sh->length >= 300 ? "very large" :
			 sh->length >= 150 ? "large" : sh->length >= 50 ? "medium" : sh->length >= 20 ? "small" :
			 "small craft");
	else
		snprintf(b, sizeof(b), "-");
	if (sh->cls)
		snprintf(b + strlen(b), sizeof(b) - strlen(b), "  class %c", sh->cls);
	y = field(y, "Size", b, C_WHITE);
	y = field(y, "Flag", sh->flag[0] ? sh->flag : "-", C_WHITE);
	snprintf(b, sizeof(b), "%lu%s%s", (unsigned long)sh->mmsi, sh->callsign[0] ? "  call " : "", sh->callsign);
	y = field(y, "MMSI", b, C_WHITE);
	y += 4;
	fmt_dist(c, sizeof(c), sh->dist_nm);
	snprintf(b, sizeof(b), "%s  %s (%d\xc2\xb0)", c, geo_compass(sh->brg), (int)sh->brg);
	y = field(y, "From home", b, C_WHITE);
	snprintf(b, sizeof(b), "%.4f, %.4f", sh->lat, sh->lon);
	y = field(y, "Position", b, C_WHITE);
	fb_text(4, SCREEN_H - 4, FONT_SMALL, "B or Tab: next ship  Esc: back", C_GREY);
	fb_text(4, SCREEN_H - 18, FONT_SMALL, "Ship data: Open Waters AIS (ais.openwaters.io)", C_DGREY);
}

static void draw_help(void)
{
	static const char *const lines[][2] = {
		{ "Arrows  + -", "move the map, zoom" },
		{ "Tab", "next aircraft, or ship if one is selected" },
		{ "Enter", "details and route" },
		{ "F  H", "follow it; home (Shift+H: here for now)" },
		{ "Q  W  B", "aircraft on/off; ships off/moving/all; next ship" },
		{ "L  Shift+L", "aircraft list; ship list (Tab: swap)" },
		{ "G", "home: postcode, Wi-Fi, ..." },
		{ "S", "settings" },
		{ "M", "next map" },
		{ "A  P", "labels; paths flown" },
		{ "C", "colour by altitude or kind" },
		{ "K", "show: all, military, airliners, ..." },
		{ "V", "map or green radar screen" },
		{ "Radar", "Shift+Left/Right: round the scope" },
		{ "Space", "update now" },
		{ "Sh+M R O", "firmware menu, restart, off" },
	};
	page_head("PicoRadar " PF_VERSION " keys");
	for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) {
		fb_text(8, 40 + 15 * (int)i, FONT_SMALLL, lines[i][0], C_YELLOW);
		fb_text(98, 40 + 15 * (int)i, FONT_SMALLL, lines[i][1], C_WHITE);
	}
	fb_text(8, SCREEN_H - 20, FONT_SMALL, "adsb.fi, adsb.lol (ODbL), adsbdb, ships: openwaters.io", C_GREY);
	fb_text(8, SCREEN_H - 6, FONT_SMALL, "beacondb.net, postcodes.io, ip-api.com", C_GREY);
}

/* ------------------------------------------------------------------ */
/* the map tile cache: counted at start, kept under the limit */

static int cache_tiles = -1;	/* -1: not counted */
static int clear_armed;		/* Settings: Enter once more to clear */
static const char *cache_doing;

static void cache_progress(int done)
{
	char b[48];
	snprintf(b, sizeof(b), "%d tiles...", done);
	app_message(cache_doing, b, "Please wait");
}

static void cache_check(void)
{
	long limit = (long)cfg.cache_mb * 1024 / CACHE_TILE_KB;	/* tiles */
	if (!cfg.cache_mb || cache_tiles < 0 || cache_tiles <= limit)
		return;
	cache_doing = "Tidying the map cache";
	cache_tiles = cache_trim(cfg.have_home ? cfg.lat : view_lat, cfg.have_home ? cfg.lon : view_lon,
				 (int)(limit * 8 / 10), cache_progress);	/* down to 80% */
	dirty = 1;
}

static void cache_clear_now(void)
{
	char b[48];
	cache_doing = "Clearing the map cache";
	int n = cache_clear(cache_progress);
	cache_tiles = 0;
	maps_close();
	snprintf(b, sizeof(b), "Map cache cleared: %d tiles", n);
	say(b);
}

static void fmt_mb(char *b, int n, long mb)
{
	if (mb >= 1000)
		snprintf(b, n, "%.1f GB", mb / 1000.0);
	else
		snprintf(b, n, "%ld MB", mb);
}

enum { SET_VIEW, SET_SOURCE, SET_LOLKEY, SET_RADIUS, SET_MAP, SET_COLOUR, SET_SHOW, SET_AIRCRAFT, SET_SHIPS, SET_LABELS, SET_PATHS,
       SET_RINGS, SET_UNITS, SET_REFRESH, SET_SWEEP, SET_PING, SET_CACHE, SET_CLEAR, SET_MAXAC, SET_CLOCK,
       SET_COUNT };
#define SET_VIS 15	/* rows on screen; the page scrolls */
static int set_top;
static int key_edit;		/* typing: 1 the adsb.lol key, 2 an airline code */
static char key_buf[64];
static int key_n;

static int refresh_s(void)
{
	int r = cfg.refresh > 0 ? cfg.refresh : cfg.source == SRC_LOCAL ? 3 : 8;
	/* told "too many requests": slower for the rest of the session, up to a minute */
	if (ac_slow && cfg.source != SRC_LOCAL) {
		r <<= ac_slow;
		if (r > 60)
			r = 60;
	}
	/* adsb.lol without a key allows 500 requests a day for each internet
	 * address: one every 3 minutes keeps inside it */
	if (cfg.source == SRC_ADSBLOL && !cfg.lol_key[0] && r < 180)
		r = 180;
	return r;
}

static void draw_settings(void)
{
	char v[64];
	page_head("Settings");
	if (set_row < set_top)
		set_top = set_row;
	if (set_row >= set_top + SET_VIS)
		set_top = set_row - SET_VIS + 1;
	if (set_top > 0)
		fb_text(SCREEN_W - 14, 16, FONT_SMALL, "^", C_GREY);
	if (set_top + SET_VIS < SET_COUNT)
		fb_text(SCREEN_W - 14, 40 + SET_VIS * 15 - 2, FONT_SMALL, "v", C_GREY);
	for (int r = set_top; r < SET_COUNT && r < set_top + SET_VIS; r++) {
		const char *name = "";
		int y = 40 + (r - set_top) * 15;
		switch (r) {
		case SET_CACHE: {
			char a[16], b2[16];
			name = "Map cache limit";
			fmt_mb(b2, sizeof(b2), cache_tiles < 0 ? 0 : (long)cache_tiles * CACHE_TILE_KB / 1024);
			if (cfg.cache_mb) {
				fmt_mb(a, sizeof(a), cfg.cache_mb);
				snprintf(v, sizeof(v), "%s (using %s)", a, b2);
			} else {
				snprintf(v, sizeof(v), "none (using %s)", b2);
			}
			break;
		}
		case SET_CLEAR:
			name = "Clear map cache";
			if (clear_armed)
				snprintf(v, sizeof(v), "Enter again: delete %d tiles", cache_tiles < 0 ? 0 : cache_tiles);
			else
				snprintf(v, sizeof(v), "Enter");
			break;
		case SET_VIEW:
			name = "Display";
			snprintf(v, sizeof(v), "%s", cfg.view == VIEW_RADAR ? "radar (green CRT)" : "map");
			break;
		case SET_LOLKEY:
			name = "adsb.lol key";
			if (cfg.lol_key[0])
				snprintf(v, sizeof(v), "%.4s... (Enter: change)", cfg.lol_key);
			else
				snprintf(v, sizeof(v), "none (Enter: type one)");
			break;
		case SET_COLOUR:
			name = "Colour by";
			snprintf(v, sizeof(v), "%s", cfg.colour ? "kind of aircraft" : "altitude");
			break;
		case SET_SHOW:
			name = "Show";
			if (cfg.show == SHOW_AIRLINE) {
				const char *al = airline_name(cfg.show_al);
				snprintf(v, sizeof(v), "%s only%s", al ? al : cfg.show_al, "");
			} else {
				snprintf(v, sizeof(v), "%s%s", show_name[cfg.show],
					 cfg.show == SHOW_ALL ? "" : "");
			}
			break;
		case SET_AIRCRAFT:
			name = "Aircraft (Q)";
			snprintf(v, sizeof(v), "%s", cfg.aircraft ? "on" : "off (not fetched)");
			break;
		case SET_SHIPS:
			name = "Ships (W)";
			{
				const char *m = cfg.ships == 0 ? "off" : cfg.ships == 1 ? "moving only" : "all";
				if (!cfg.ships)
					snprintf(v, sizeof(v), "%s", m);
				else if (ships_err[0])
					snprintf(v, sizeof(v), "%s: %s", m, ships_err);
				else if (ships_got >= 0)
					snprintf(v, sizeof(v), "%s: %d found", m, ships_got);
				else
					snprintf(v, sizeof(v), "%s: waiting", m);
			}
			break;
		case SET_PING:
			name = "Radar ping";
			snprintf(v, sizeof(v), "%s%s", ping_desc[cfg.ping], cfg.ping ? " (radar only)" : "");
			break;
		case SET_MAXAC:
			name = "Max aircraft";
			if (cfg.max_ac != tab.max)
				snprintf(v, sizeof(v), "%d (now %d: restart)", cfg.max_ac, tab.max);
			else
				snprintf(v, sizeof(v), "%d%s", cfg.max_ac, tab.dropped ? " (full now)" : "");
			break;
		case SET_CLOCK:
			name = "CPU clock";
			if (cfg.clock != (int)plat_cpu_mhz())
				snprintf(v, sizeof(v), "%d MHz (now %d: restart)", cfg.clock, (int)plat_cpu_mhz());
			else
				snprintf(v, sizeof(v), "%d MHz%s", cfg.clock, cfg.clock > 150 ? " (overclocked)" : "");
			break;
		case SET_PATHS:
			name = "Paths flown";
			snprintf(v, sizeof(v), "%s", label_name[cfg.paths]);
			break;
		case SET_SWEEP:
			name = "Radar sweep";
			snprintf(v, sizeof(v), "%d s a turn", cfg.sweep);
			break;
		case SET_SOURCE:
			name = "Source";
			snprintf(v, sizeof(v), "%s%s", src_name[cfg.source],
				 cfg.source == SRC_ADSBLOL && !cfg.lol_key[0] ? " (no key: every 3 min)" :
				 cfg.source == SRC_AIRPLANES ? " (feeders only)" : "");
			break;
		case SET_RADIUS:
			name = "Radius";
			snprintf(v, sizeof(v), "%d nm", cfg.radius);
			break;
		case SET_MAP:
			name = "Map";
			snprintf(v, sizeof(v), "%s", cur_map >= 0 ? maps[cur_map].name : "none (plain)");
			break;
		case SET_LABELS:
			name = "Labels";
			snprintf(v, sizeof(v), "%s", label_name[cfg.labels]);
			break;
		case SET_RINGS:
			name = "Range rings";
			snprintf(v, sizeof(v), "%s", cfg.rings ? "on" : "off");
			break;
		case SET_UNITS:
			name = "Units";
			snprintf(v, sizeof(v), "%s", cfg.metric ? "metric" : "ft, kt, nm");
			break;
		case SET_REFRESH:
			name = "Update every";
			snprintf(v, sizeof(v), "%d s%s%s", refresh_s(), cfg.refresh ? "" : " (auto)",
				 ac_slow ? ", slowed (limit)" : "");
			break;
		}
		if (r == set_row)
			fb_fill(0, y - 11, SCREEN_W - 16, 15, clear_armed && r == SET_CLEAR ? RGB(120, 40, 40) : RGB(50, 70, 110));
		fb_text(8, y, FONT_SMALLL, name, C_GREY);
		fb_text_fit(120, y, FONT_SMALLL, v, SCREEN_W - 126, C_WHITE);
	}
	{
		int y = 40 + SET_VIS * 15 - 4;
		snprintf(v, sizeof(v), "Local: %s", cfg.local_url[0] ? cfg.local_url :
			 "set local_url= in /PICORADAR/PICORADAR.CFG");
		fb_text_fit(8, y + 14, FONT_SMALL, v, SCREEN_W - 16, C_GREY);
		snprintf(v, sizeof(v), "Wi-Fi: %s  %s   RAM free %lu KB  PSRAM %s", cfg.ssid[0] ? cfg.ssid : "-",
			 net_ip(), (unsigned long)(plat_free_mem() / 1024),
			 plat_xram_size() ? plat_xram_state() : "off");
		fb_text_fit(8, y + 30, FONT_SMALL, v, SCREEN_W - 16, C_GREY);
	}
	if (key_edit) {	/* the key box, over the bottom of the page */
		int x;
		fb_fill(0, 226, SCREEN_W, SCREEN_H - 226, C_BAR);
		fb_text(8, 244, FONT_TEXT, key_edit == 2 ? "Airline: ICAO code (RYR, EZY, BAW...)" :
			"adsb.lol API key (sent as x-api-key):", C_GREY);
		fb_fill(8, 252, SCREEN_W - 16, 24, C_BLACK);
		fb_rect(8, 252, SCREEN_W - 16, 24, C_GREY);
		/* the end of a long key stays in view */
		{
			const char *k = key_buf;
			while (*k && fb_text_w(FONT_TEXT, k) > SCREEN_W - 30)
				k++;
			x = fb_text(12, 270, FONT_TEXT, k, C_WHITE);
		}
		if ((plat_ms() / 500) & 1)
			fb_vline(x + 1, 256, 16, C_YELLOW);
		fb_text(8, 294, FONT_SMALL, key_edit == 2 ? "Enter: show only this airline   Esc: cancel" :
			"Enter: save (empty: no key)   Esc: cancel", C_GREY);
		return;
	}
	fb_text(4, SCREEN_H - 4, FONT_SMALL, "Up/Down choose  Left/Right change  Esc back", C_GREY);
}

static void draw_locate(void)
{
	char b[80];
	page_head("Home position");
	if (cfg.have_home)
		snprintf(b, sizeof(b), "%.5f, %.5f  (%s)", cfg.lat, cfg.lon,
			 cfg.home_how[0] ? cfg.home_how : "manual");
	else
		snprintf(b, sizeof(b), "not set");
	fb_text(8, 44, FONT_SMALLL, b, C_WHITE);
	if (loc_menu == 1) {
		fb_text(8, 80, FONT_TEXT, "Latitude, longitude or UK postcode:", C_GREY);
		fb_fill(8, 90, SCREEN_W - 16, 24, C_BLACK);
		fb_rect(8, 90, SCREEN_W - 16, 24, C_GREY);
		int x = fb_text(12, 108, FONT_TEXT, edit, C_WHITE);
		if ((plat_ms() / 500) & 1)
			fb_vline(x + 1, 94, 16, C_YELLOW);
		fb_text(8, 136, FONT_SMALL, "e.g.  51.1537, -0.1821   or   RH6 0NP", C_GREY);
		fb_text(8, 150, FONT_SMALL, "Enter: set   Esc: back", C_GREY);
	} else {
		static const char *const items[] = {
			"1  Type a position or UK postcode",
			"2  Wi-Fi scan  (beacondb.net)",
			"3  Internet address  (ip-api.com, rough)",
			"4  Use the centre of the map",
		};
		for (int i = 0; i < 4; i++)
			fb_text(8, 80 + i * 22, FONT_TEXT, items[i], C_WHITE);
		fb_text(8, 180, FONT_SMALL, "Wi-Fi: nearby access points are looked up in the", C_GREY);
		fb_text(8, 193, FONT_SMALL, "open BeaconDB database (no account needed). Their", C_GREY);
		fb_text(8, 206, FONT_SMALL, "addresses (not names) are sent, nothing else.", C_GREY);
	}
	if (loc_msg[0])
		fb_text_fit(8, 240, FONT_TEXT, loc_msg, SCREEN_W - 16, C_YELLOW);
	fb_text(4, SCREEN_H - 4, FONT_SMALL, "Esc: back", C_GREY);
}

static void draw(void)
{
	switch (screen) {
	case S_MAP: draw_map(); break;
	case S_LIST: draw_list(); break;
	case S_DETAIL: draw_detail(); break;
	case S_SHIP: draw_ship_page(); break;
	case S_HELP: draw_help(); break;
	case S_SETTINGS: draw_settings(); break;
	case S_LOCATE: draw_locate(); break;
	}
	if (toast[0] && plat_ms() < toast_until) {
		int w = fb_text_w(FONT_TEXT, toast) + 16;
		/* on the map, below the middle; on the other pages over the bottom
		 * line of hints, so it never covers the row being changed */
		int x = (SCREEN_W - w) / 2, y = screen == S_MAP ? SCREEN_H / 2 + 60 : SCREEN_H - 24;
		fb_fill(x, y, w, 24, C_BLACK);
		fb_rect(x, y, w, 24, C_YELLOW);
		fb_text(x + 8, y + 17, FONT_TEXT, toast, C_WHITE);
	} else {
		toast[0] = 0;
	}
	plat_present(fb);
}

void app_message(const char *title, const char *l1, const char *l2)
{
	page_head(title);
	if (l1)
		fb_text(8, 60, FONT_TEXT, l1, C_WHITE);
	if (l2)
		fb_text(8, 84, FONT_SMALLL, l2, C_GREY);
	plat_present(fb);
}

/* ------------------------------------------------------------------ */
/* network jobs */

static void sink_small(void *arg, const char *d, int n)
{
	(void)arg;
	if (small_n + n > (int)sizeof(small) - 1)
		n = (int)sizeof(small) - 1 - small_n;
	if (n > 0) {
		memcpy(small + small_n, d, (size_t)n);
		small_n += n;
		small[small_n] = 0;
	}
}

static void sink_ac(void *arg, const char *d, int n)
{
	(void)arg;
	adsb_feed(&parser, d, n);
}

static int start_job(int j, const char *url, const char *post)
{
	small_n = 0;
	small[0] = 0;
	if (j == J_AC)
		adsb_begin(&parser, &tab);
	if (http_begin(url, post, j == J_AC ? sink_ac : sink_small, NULL)) {
		snprintf(last_err, sizeof(last_err), "%s", http_error());
		return -1;
	}
	job = j;
	fetch_started = plat_ms();
	dirty = 1;
	return 0;
}

static void fetch_aircraft(void)
{
	char url[160];
	double la = cfg.have_home ? cfg.lat : view_lat, lo = cfg.have_home ? cfg.lon : view_lon;
	/* follow: ask around the aircraft so it stays in the list */
	ac_t *s = selected();
	if (follow && s && s->has_pos && cfg.source != SRC_LOCAL) {
		la = s->lat;
		lo = s->lon;
	}
	tab.home_lat = cfg.have_home ? cfg.lat : la;
	tab.home_lon = cfg.have_home ? cfg.lon : lo;
	switch (cfg.source) {
	case SRC_LOCAL:
		snprintf(url, sizeof(url), "%s", cfg.local_url);
		break;
	case SRC_ADSBLOL:
		snprintf(url, sizeof(url), "https://api.adsb.lol/v2/point/%.4f/%.4f/%d", la, lo, cfg.radius);
		break;
	case SRC_ADSBFI:
		snprintf(url, sizeof(url), "https://opendata.adsb.fi/api/v3/lat/%.4f/lon/%.4f/dist/%d",
			 la, lo, cfg.radius);
		break;
	default:
		snprintf(url, sizeof(url), "https://api.airplanes.live/v2/point/%.4f/%.4f/%d", la, lo,
			 cfg.radius);
		break;
	}
	last_fetch = plat_ms();
	ac_last_req = last_fetch;
	if (cfg.source == SRC_ADSBLOL && cfg.lol_key[0]) {
		char hb[96];
		snprintf(hb, sizeof(hb), "x-api-key: %s", cfg.lol_key);
		http_header(hb);
	}
	if (start_job(J_AC, url, NULL))
		fetch_fail = 1;
}

static void sink_ships(void *arg, const char *d, int n)
{
	(void)arg;
	ships_feed(&sparser, d, n);
}

/* ships in a box the size of the aircraft radius, from Open Waters AIS */
static void fetch_ships(void)
{
	char url[160];
	double la = cfg.have_home ? cfg.lat : view_lat, lo = cfg.have_home ? cfg.lon : view_lon;
	double dla = cfg.radius / 60.0, dlo = dla / fmax(0.2, cos(la * M_PI / 180));
	if (4 * dla * dlo > 95) {	/* anonymous requests: at most 100 square degrees */
		double k = sqrt(95 / (4 * dla * dlo));
		dla *= k;
		dlo *= k;
	}
	ships_fetch = plat_ms();
	if (ships_init(&ships)) {
		snprintf(last_err, sizeof(last_err), "no memory for ships");
		return;
	}
	ships.home_lat = la;
	ships.home_lon = lo;
	/* ships only (no buoys or base stations), heard in the last 15 minutes
	 * (the area default is 7 days: half a megabyte around the Solent; an hour
	 * still 280 KB). Ships report at least every 3 minutes at anchor or
	 * moored, every few seconds under way.  Moving only asks for half a knot
	 * or more, so the server leaves the rest out */
	snprintf(url, sizeof(url), "https://ais.openwaters.io/v1/vessels?bbox=%.3f,%.3f,%.3f,%.3f"
		 "&kind=vessel&max_age=15m%s", la - dla, lo - dlo, la + dla, lo + dlo,
		 cfg.ships == 1 ? "&min_sog=0.5" : "");
	ships_begin(&sparser, &ships);
	if (http_begin(url, NULL, sink_ships, NULL)) {
		ships_end(&sparser, 0);
		snprintf(ships_err, sizeof(ships_err), "%s", http_error());
		return;
	}
	job = J_SHIPS;
	fetch_started = plat_ms();
}

static void say_ships_err(void)
{
	char b[64];
	snprintf(b, sizeof(b), "Ships: %s", ships_err);
	say(b);
}

static void sink_tile(void *arg, const char *d, int n)
{
	(void)arg;
	tiledec_feed(d, n);
}

/* the next map tile the screen is waiting for */
static int fetch_tile(void)
{
	char url[160], path[96];
	int jpeg;
	if (cur_map < 0 || !maps_next_want(&tj.z, &tj.x, &tj.y, &jpeg, url, sizeof(url), path, sizeof(path)))
		return 0;
	if (tiledec_begin(path, jpeg)) {
		snprintf(tile_err, sizeof(tile_err), "map: %s", tiledec_error());
		tile_err_at = plat_ms();
		maps_tile_done(tj.z, tj.x, tj.y, 0);
		return 0;
	}
	small_n = 0;
	http_keepalive(1);	/* the next tiles come from the same server */
	if (http_begin(url, NULL, sink_tile, NULL)) {
		tiledec_end(0);
		maps_tile_done(tj.z, tj.x, tj.y, 0);
		return 0;
	}
	job = J_TILE;
	fetch_started = plat_ms();
	return 1;
}

static void fetch_route(void)
{
	char url[96];
	det.route_state = 1;
	snprintf(url, sizeof(url), "https://api.adsbdb.com/v0/callsign/%s", det.cs);
	if (start_job(J_ROUTE, url, NULL))
		det.route_state = 3;
}

static void fetch_info(void)
{
	char url[96];
	det.info_state = 1;
	snprintf(url, sizeof(url), "https://api.adsbdb.com/v0/aircraft/%06lX",
		 (unsigned long)(det.hex & 0xffffff));
	if (start_job(J_INFO, url, NULL))
		det.info_state = 3;
}

static void place(const char *path_iata, const char *path_name, const char *path_town, char *out, int n)
{
	char iata[8], name[48], town[32];
	json_get(small, small_n, path_iata, iata, sizeof(iata));
	json_get(small, small_n, path_name, name, sizeof(name));
	json_get(small, small_n, path_town, town, sizeof(town));
	snprintf(out, n, "%s  %s%s%s", iata, name[0] ? name : town,
		 town[0] && name[0] && !strstr(name, town) ? ", " : "", town[0] && name[0] && !strstr(name, town) ? town : "");
}

static void set_home(double lat, double lon, const char *how)
{
	temp_home = 0;
	home_default = 0;
	cfg.lat = lat;
	cfg.lon = lon;
	if (!cfg.have_home && cfg.zoom < 9)
		cfg.zoom = 9;
	if (!cfg.have_home && screen == S_LOCATE && !loc_menu)
		screen = S_MAP;
	cfg.have_home = 1;
	snprintf(cfg.home_how, sizeof(cfg.home_how), "%s", how);
	view_lat = lat;
	view_lon = lon;
	follow = 0;
	cfg_changed();
	adsb_measure(&tab, cfg.lat, cfg.lon);
	ships_measure(&ships, cfg.lat, cfg.lon);
	rebuild_sorted();
	last_fetch = 0;		/* fetch around the new home now */
	ships_fetch = 0;
	snprintf(loc_msg, sizeof(loc_msg), "Home set: %.4f, %.4f (%s)", lat, lon, how);
}

static void job_done(int ok)
{
	int j = job, st = http_status();
	job = J_NONE;
	dirty = 1;
	switch (j) {
	case J_AC:
		adsb_end(&parser, ok && st == 200);
		if (ok && st == 200) {
			last_ok = plat_ms();
			ac_fails = 0;
			fetch_fail = 0;
			last_err[0] = 0;
			if (cfg.have_home)
				adsb_measure(&tab, cfg.lat, cfg.lon);
			else
				adsb_measure(&tab, view_lat, view_lon);
			rebuild_sorted();
			if (sel_hex && !selected()) {
				sel_hex = 0;
				follow = 0;
			}
		} else {
			fetch_fail = 1;
			if (ac_fails < 10)
				ac_fails++;
			/* adsb.fi counts refused and bad requests (400, 401, 403, 404,
			 * 429) toward its limit, and a run of them gets the address
			 * blocked for a while: after a 4xx, wait at least a minute */
			if (ok && st >= 400 && st < 500 && st != 429 && st != 401 && st != 403)
				ac_hold_until = plat_ms() + 60000;
			if (ok && (st == 401 || st == 403) && cfg.source == SRC_AIRPLANES) {
				/* airplanes.live only serves its feeders now: move on */
				cfg.source = SRC_ADSBFI;
				cfg_changed();
				last_fetch = 0;
				fetch_fail = 0;
				last_err[0] = 0;
				say("airplanes.live refused (feeders only): using adsb.fi");
			} else if (ok && (st == 401 || st == 403)) {	/* refused: don't keep asking */
				ac_hold_until = plat_ms() + 30u * 60 * 1000;
				snprintf(last_err, sizeof(last_err), "%s refused (%d): try another", src_name[cfg.source], st);
			} else if (ok && st == 429) {	/* over its limit: wait as long as it says */
				if (ac_slow < 3)
					ac_slow++;	/* and ask less often after: 16, 32, then 60 s */
				char ra[16];
				long secs = http_reply_header("Retry-After", ra, sizeof(ra)) > 0 ? atol(ra) : 600;
				if (secs < 60)
					secs = 60;
				if (secs > 86400)
					secs = 86400;
				ac_hold_until = plat_ms() + (uint32_t)secs * 1000;
				snprintf(last_err, sizeof(last_err), "%s: limit, wait %ld min",
					 src_name[cfg.source], (secs + 59) / 60);
			} else if (ok)
				snprintf(last_err, sizeof(last_err), "%s: HTTP %d", src_name[cfg.source], st);
			else
				snprintf(last_err, sizeof(last_err), "%s", http_error());
		}
		break;
	case J_ROUTE:
		if (ok && st == 200 && json_get(small, small_n, "response.flightroute", NULL, 0) == JT_OBJECT) {
			place("response.flightroute.origin.iata_code", "response.flightroute.origin.name",
			      "response.flightroute.origin.municipality", det.from, sizeof(det.from));
			place("response.flightroute.destination.iata_code",
			      "response.flightroute.destination.name",
			      "response.flightroute.destination.municipality", det.to, sizeof(det.to));
			json_get(small, small_n, "response.flightroute.airline.name", det.airline,
				 sizeof(det.airline));
			det.route_state = 2;
		} else {
			det.route_state = 3;
		}
		break;
	case J_INFO:
		if (ok && st == 200 && json_get(small, small_n, "response.aircraft", NULL, 0) == JT_OBJECT) {
			json_get(small, small_n, "response.aircraft.manufacturer", det.mfr, sizeof(det.mfr));
			json_get(small, small_n, "response.aircraft.type", det.model, sizeof(det.model));
			json_get(small, small_n, "response.aircraft.registered_owner", det.owner, sizeof(det.owner));
			json_get(small, small_n, "response.aircraft.registration", det.reg, sizeof(det.reg));
			json_get(small, small_n, "response.aircraft.registered_owner_country_name", det.country,
				 sizeof(det.country));
			det.info_state = 2;
		} else {
			det.info_state = 3;
		}
		break;
	case J_BEACON: {
		int f1, f2;
		double la = json_num(small, small_n, "location.lat", &f1);
		double lo = json_num(small, small_n, "location.lng", &f2);
		loc_state = 0;
		if (ok && st == 200 && f1 && f2) {
			set_home(la, lo, "wifi");
			snprintf(loc_msg + strlen(loc_msg), sizeof(loc_msg) - strlen(loc_msg), " +-%.0fm",
				 json_num(small, small_n, "accuracy", NULL));
		} else if (ok && st == 404) {
			snprintf(loc_msg, sizeof(loc_msg), "BeaconDB doesn't know these access points yet");
		} else {
			snprintf(loc_msg, sizeof(loc_msg), "Wi-Fi lookup failed: %s",
				 ok ? "bad reply" : http_error());
		}
		break;
	}
	case J_IP: {
		int f1, f2;
		double la = json_num(small, small_n, "lat", &f1), lo = json_num(small, small_n, "lon", &f2);
		char city[32];
		loc_state = 0;
		json_get(small, small_n, "city", city, sizeof(city));
		if (ok && st == 200 && f1 && f2) {
			set_home(la, lo, "ip");
			if (city[0])
				snprintf(loc_msg, sizeof(loc_msg), "Home set near %s (rough)", city);
		} else {
			snprintf(loc_msg, sizeof(loc_msg), "IP lookup failed: %s", ok ? "bad reply" : http_error());
		}
		break;
	}
	case J_TILE: {
		int good = tiledec_end(ok && st == 200) == 0;
#ifdef PF_DEBUG
		printf("tile %d/%ld/%ld ok=%d st=%d good=%d %s\n", tj.z, tj.x, tj.y, ok, st, good, tiledec_error());
#endif
		maps_tile_done(tj.z, tj.x, tj.y, good);
		if (good) {
			dirty = 1;
			if (cache_tiles >= 0) {
				cache_tiles++;
				cache_check();
			}
		}
		if (!good) {
			if (ok && st != 200)
				snprintf(tile_err, sizeof(tile_err), "map tiles: HTTP %d", st);
			else
				snprintf(tile_err, sizeof(tile_err), "map: %s", ok ? tiledec_error() : http_error());
			tile_err_at = plat_ms();
		}
		break;
	}
	case J_SHIPS:
		ships_end(&sparser, ok && st == 200);
		if (ok && st == 200) {
			ships_ok = plat_ms();
			ships_got = sparser.count;
			ships_err[0] = 0;
			if (sel_ship && !sel_ship_p())
				sel_ship = 0;
		} else {
			if (ok)
				snprintf(ships_err, sizeof(ships_err), "HTTP %d", st);
			else
				snprintf(ships_err, sizeof(ships_err), "%s", http_error());
			if (ok && st == 429)
				ships_fetch = plat_ms() + 60000;	/* over the anonymous limit: wait a minute more */
			say_ships_err();
		}
		break;
	case J_POSTCODE: {
		int f1, f2;
		double la = json_num(small, small_n, "result.latitude", &f1);
		double lo = json_num(small, small_n, "result.longitude", &f2);
		loc_state = 0;
		if (ok && st == 200 && f1 && f2) {
			set_home(la, lo, "postcode");
			loc_menu = 0;
		} else {
			snprintf(loc_msg, sizeof(loc_msg), ok && st == 404 ? "Postcode not found" :
				 "Postcode lookup failed");
		}
		break;
	}
	}
}

static void wifi_locate_start(void)
{
	if (net_state() != NET_UP) {
		snprintf(loc_msg, sizeof(loc_msg), "Needs Wi-Fi first");
		return;
	}
	if (wifi_scan_begin()) {
		snprintf(loc_msg, sizeof(loc_msg), "Could not start a Wi-Fi scan");
		return;
	}
	loc_state = 1;
	snprintf(loc_msg, sizeof(loc_msg), "Scanning for access points...");
}

static void wifi_locate_poll(void)
{
	static char body[24 * 80 + 64];
	int n = 0;
	if (!wifi_scan_poll(aps, 24, &naps))
		return;
	if (naps < 2) {
		loc_state = 0;
		snprintf(loc_msg, sizeof(loc_msg), "Only %d access point(s) seen: need 2+", naps);
		dirty = 1;
		return;
	}
	n += snprintf(body + n, sizeof(body) - n, "{\"considerIp\":false,\"wifiAccessPoints\":[");
	for (int i = 0; i < naps; i++)
		n += snprintf(body + n, sizeof(body) - n,
			      "%s{\"macAddress\":\"%02x:%02x:%02x:%02x:%02x:%02x\",\"signalStrength\":%d,\"channel\":%d}",
			      i ? "," : "", aps[i].bssid[0], aps[i].bssid[1], aps[i].bssid[2],
			      aps[i].bssid[3], aps[i].bssid[4], aps[i].bssid[5], aps[i].rssi, aps[i].channel);
	snprintf(body + n, sizeof(body) - n, "]}");
	loc_state = 2;
	snprintf(loc_msg, sizeof(loc_msg), "Looking up %d access points...", naps);
	dirty = 1;
	if (job != J_NONE)
		http_abort(), job_done(0);
	if (start_job(J_BEACON, "https://api.beacondb.net/v1/geolocate", body)) {
		loc_state = 0;
		snprintf(loc_msg, sizeof(loc_msg), "Wi-Fi lookup failed: %s", last_err);
	}
}

static void ip_locate(void)
{
	if (net_state() != NET_UP) {
		snprintf(loc_msg, sizeof(loc_msg), "Needs Wi-Fi first");
		return;
	}
	if (job != J_NONE)
		http_abort(), job_done(0);
	loc_state = 2;
	snprintf(loc_msg, sizeof(loc_msg), "Asking ip-api.com...");
	if (start_job(J_IP, "http://ip-api.com/json/?fields=status,lat,lon,city", NULL))
		loc_state = 0;
}

/* "51.15, -0.18", "51.15 -0.18" or a UK postcode */
static void locate_typed(void)
{
	double la, lo;
	char *e1, *e2;
	la = strtod(edit, &e1);
	while (*e1 == ' ' || *e1 == ',')
		e1++;
	lo = strtod(e1, &e2);
	if (e1 != edit && e2 != e1 && !*e2 && la >= -90 && la <= 90 && lo >= -180 && lo <= 180) {
		set_home(la, lo, "manual");
		loc_menu = 0;
		return;
	}
	/* a postcode: letters and digits only */
	char pc[16];
	int n = 0;
	for (const char *s = edit; *s && n < 15; s++)
		if (isalnum((unsigned char)*s))
			pc[n++] = (char)toupper((unsigned char)*s);
	pc[n] = 0;
	if (n < 5 || n > 7 || !isalpha((unsigned char)pc[0])) {
		snprintf(loc_msg, sizeof(loc_msg), "Not a position or a UK postcode");
		return;
	}
	if (net_state() != NET_UP) {
		snprintf(loc_msg, sizeof(loc_msg), "Needs Wi-Fi for a postcode");
		return;
	}
	char url[80];
	snprintf(url, sizeof(url), "https://api.postcodes.io/postcodes/%s", pc);
	if (job != J_NONE)
		http_abort(), job_done(0);
	loc_state = 2;
	snprintf(loc_msg, sizeof(loc_msg), "Looking up %s...", pc);
	if (start_job(J_POSTCODE, url, NULL))
		loc_state = 0;
}

/* ------------------------------------------------------------------ */
/* keys */

static void select_step(int dir)
{
	int cur = -1;
	if (!nsorted)
		return;
	for (int k = 0; k < nsorted; k++)
		if (tab.ac[sorted[k]].hex == sel_hex)
			cur = k;
	/* only aircraft with a position */
	for (int tries = 0; tries < nsorted; tries++) {
		cur = cur < 0 ? (dir > 0 ? 0 : nsorted - 1) : (cur + dir + nsorted) % nsorted;
		if (tab.ac[sorted[cur]].has_pos)
			break;
	}
	sel_hex = tab.ac[sorted[cur]].hex;
	sel_ship = 0;
	dirty = 1;
}

/* the next ship, nearest first */
static void ship_step(int dir)
{
	static int idx[SHIPS_MAX];
	int n, cur = -1;
	if (!cfg.ships || !ships.s)
		return;
	n = ships_sorted(idx);
	if (!n) {
		say("No ships in range");
		return;
	}
	for (int k = 0; k < n; k++)
		if (ships.s[idx[k]].mmsi == sel_ship)
			cur = k;
	cur = cur < 0 ? (dir > 0 ? 0 : n - 1) : (cur + dir + n) % n;
	sel_ship = ships.s[idx[cur]].mmsi;
	sel_hex = 0;
	follow = 0;
	dirty = 1;
}

/* radar: the next aircraft round the scope, clockwise (dir 1) or back,
 * among those within its range */
static void select_bearing(int dir)
{
	float cur = -1, best_d = 1e9f;
	double cla, clo;
	ac_t *best = NULL, *s = selected();
	ship_t *ss = sel_ship_p();
	radar_centre(&cla, &clo);
	if (ss) {	/* a ship selected: the next ship round the scope */
		ship_t *bs = NULL;
		cur = (float)geo_bearing(cla, clo, ss->lat, ss->lon);
		for (int i = 0; i < ships.n; i++) {
			ship_t *sh = &ships.s[i];
			float d, b;
			if (sh == ss || !ship_visible(sh) || geo_dist_nm(cla, clo, sh->lat, sh->lon) > rrange())
				continue;
			b = (float)geo_bearing(cla, clo, sh->lat, sh->lon);
			d = dir > 0 ? b - cur : cur - b;
			while (d <= 0)
				d += 360;
			if (d < best_d) {
				best_d = d;
				bs = sh;
			}
		}
		if (bs) {
			sel_ship = bs->mmsi;
			dirty = 1;
		}
		return;
	}
	if (s && s->has_pos)
		cur = (float)geo_bearing(cla, clo, s->lat, s->lon);
	for (int i = 0; i < tab.n; i++) {
		ac_t *a = &tab.ac[i];
		float d, b;
		if (!a->has_pos || a == s || !ac_visible(a) ||
		    geo_dist_nm(cla, clo, a->lat, a->lon) > rrange())
			continue;
		b = (float)geo_bearing(cla, clo, a->lat, a->lon);
		if (cur < 0)	/* nothing selected: start from north */
			d = dir > 0 ? b : 360 - b;
		else
			d = dir > 0 ? b - cur : cur - b;
		while (d <= 0)
			d += 360;
		if (d < best_d) {
			best_d = d;
			best = a;
		}
	}
	if (best) {
		sel_hex = best->hex;
		sel_ship = 0;
		dirty = 1;
	}
}

static void open_detail(void)
{
	ac_t *a = selected();
	if (sel_ship_p()) {
		screen = S_SHIP;
		dirty = 1;
		return;
	}
	if (!a)
		return;
	if (det.hex != a->hex) {
		memset(&det, 0, sizeof(det));
		det.hex = a->hex;
		snprintf(det.cs, sizeof(det.cs), "%s", a->flight);
		if (!a->flight[0])
			det.route_state = 3;
	}
	screen = S_DETAIL;
	dirty = 1;
}

static void zoom(int d)
{
	int z = cfg.zoom + d;
	if (z < ZOOM_MIN || z > ZOOM_MAX)
		return;
	cfg.zoom = z;
	cfg_changed();
	dirty = 1;
}

static void cycle_map(void)
{
	if (!nmaps) {
		say("No maps in /PICORADAR/MAPS");
		return;
	}
	cur_map = cur_map + 1 >= nmaps ? -1 : cur_map + 1;
	tile_err[0] = 0;
	snprintf(cfg.map, sizeof(cfg.map), "%s", cur_map >= 0 ? maps[cur_map].dir : "none");
	maps_close();
	cfg_changed();
	say(cur_map >= 0 ? maps[cur_map].name : "No map");
}

static void change_setting(int d)
{
	switch (set_row) {
	case SET_LOLKEY:
		return;
	case SET_VIEW:
		cfg.view = !cfg.view;
		sweep_last = -1;
		break;
	case SET_PATHS:
		cfg.paths = (cfg.paths + d + 3) % 3;
		break;
	case SET_COLOUR:
		cfg.colour = !cfg.colour;
		break;
	case SET_AIRCRAFT:
		cfg.aircraft = !cfg.aircraft;
		if (!cfg.aircraft) {
			sel_hex = 0;
			follow = 0;
		} else {
			last_fetch = 0;
		}
		rebuild_sorted();
		break;
	case SET_SHIPS:
		cfg.ships = (cfg.ships + d + 3) % 3;
		if (!cfg.ships)
			sel_ship = 0;
		ships_fetch = 0;
		break;
	case SET_PING:
		cfg.ping = (cfg.ping + d + 5) % 5;
		if (cfg.ping)
			plat_ping(cfg.ping);	/* hear it */
		break;
	case SET_CACHE: {
		static const int m[] = { 0, 250, 500, 1000, 2000, 4000 };
		int i = 0;
		while (i < 5 && m[i] != cfg.cache_mb)
			i++;
		i = (i + d + 6) % 6;
		cfg.cache_mb = m[i];
		cache_check();	/* a smaller limit: trim now */
		break;
	}
	case SET_CLEAR:
		return;
	case SET_MAXAC: {
		static const int m[] = { 100, 200, 300, 400, 500, 600, 800 };
		int i = 0;
		while (i < 6 && m[i] < cfg.max_ac)
			i++;
		i = (i + d + 7) % 7;
		cfg.max_ac = m[i];
		break;
	}
	case SET_CLOCK:
		cfg.clock = cfg.clock == 200 ? 150 : 200;
		break;
	case SET_SHOW:
		cfg.show = (cfg.show + d + SHOW_COUNT) % SHOW_COUNT;
		if (cfg.show == SHOW_AIRLINE && !cfg.show_al[0]) {	/* ask which */
			key_n = 0;
			key_buf[0] = 0;
			key_edit = 2;
			cfg.show = SHOW_ALL;
		}
		rebuild_sorted();
		break;
	case SET_SWEEP:
		cfg.sweep += d;
		if (cfg.sweep < 2)
			cfg.sweep = 10;
		if (cfg.sweep > 10)
			cfg.sweep = 2;
		break;
	case SET_SOURCE:
		do
			cfg.source = (cfg.source + d + SRC_COUNT) % SRC_COUNT;
		while (cfg.source == SRC_LOCAL && !cfg.local_url[0]);
		tab.n = 0;
		nsorted = 0;
		sel_hex = 0;
		last_ok = 0;
		last_fetch = 0;
		ac_hold_until = 0;	/* a different source: its own limits */
		ac_fails = 0;
		ac_slow = 0;
		fetch_fail = 0;
		last_err[0] = 0;
		if (job == J_AC)
			http_abort(), job_done(0);
		break;
	case SET_RADIUS: {
		int i = 0;
		while (i < (int)(sizeof(radii) / sizeof(radii[0])) - 1 && radii[i] < cfg.radius)
			i++;
		i += d;
		if (i < 0)
			i = 0;
		if (i >= (int)(sizeof(radii) / sizeof(radii[0])))
			i = (int)(sizeof(radii) / sizeof(radii[0])) - 1;
		cfg.radius = radii[i];
		last_fetch = 0;
		break;
	}
	case SET_MAP:
		cycle_map();
		toast[0] = 0;
		break;
	case SET_LABELS:
		cfg.labels = (cfg.labels + d + 3) % 3;
		break;
	case SET_RINGS:
		cfg.rings = !cfg.rings;
		break;
	case SET_UNITS:
		cfg.metric = !cfg.metric;
		break;
	case SET_REFRESH: {
		static const int r[] = { 0, 2, 3, 5, 8, 10, 15, 30, 60 };
		int i = 0;
		while (i < 8 && r[i] != cfg.refresh)
			i++;
		i = (i + d + 9) % 9;
		cfg.refresh = r[i];
		break;
	}
	}
	cfg_changed();
}

static void key(int k, int mods)
{
	dirty = 1;
	/* everywhere */
	if ((mods & KM_SHIFT) && (k == 'M' || k == 'm')) {
		if (cfg_dirty)
			cfg_save();
		plat_loader_menu();
	}
	if ((mods & KM_SHIFT) && (k == 'R' || k == 'r')) {
		if (cfg_dirty)
			cfg_save();
		plat_restart();
	}
	if ((mods & KM_SHIFT) && (k == 'O' || k == 'o')) {
		if (cfg_dirty)
			cfg_save();
		app_message("PicoRadar", "Switching off...", NULL);
		plat_power_off();
	}
	switch (screen) {
	case S_MAP:
		if (cfg.view == VIEW_RADAR) {	/* arrows move it, as on the map */
			if ((k == K_LEFT || k == K_RIGHT) && (mods & KM_SHIFT)) {	/* round the scope */
				select_bearing(k == K_RIGHT ? 1 : -1);
				break;
			}
			if (k == K_UP || k == K_DOWN || k == K_LEFT || k == K_RIGHT) {
				radar_pan(k == K_LEFT ? -1 : k == K_RIGHT ? 1 : 0,
					  k == K_UP ? -1 : k == K_DOWN ? 1 : 0);
				break;
			}
		}
		switch (k) {
		case K_UP: pan(0, -80); break;
		case K_DOWN: pan(0, 80); break;
		case K_LEFT: pan(-80, 0); break;
		case K_RIGHT: pan(80, 0); break;
		case '+': case '=': zoom(1); break;
		case '-': case '_': zoom(-1); break;
		case 'v': case 'V':
			cfg.view = !cfg.view;
			sweep_last = -1;
			cfg_changed();
			break;
		/* Tab steps among the same kind as the selection: ships after a
		 * ship, aircraft otherwise (B always steps through ships) */
		case K_TAB:
			if (sel_ship_p() || !cfg.aircraft)
				ship_step(mods & KM_SHIFT ? -1 : 1);
			else
				select_step(mods & KM_SHIFT ? -1 : 1);
			break;
		case 'n':
			if (sel_ship_p() || !cfg.aircraft)
				ship_step(1);
			else
				select_step(1);
			break;
		case 'p': case 'P':
			cfg.paths = (cfg.paths + 1) % 3;
			cfg_changed();
			say(cfg.paths == 0 ? "Paths: all" : cfg.paths == 1 ? "Paths: selected" : "Paths: off");
			break;
		case K_ENTER: open_detail(); break;
		case K_ESC: sel_hex = 0; sel_ship = 0; follow = 0; break;
		case 'b': case 'B':
			if (!cfg.ships)
				say("Ships are off (W to switch on)");
			else
				ship_step(mods & KM_SHIFT ? -1 : 1);
			break;
		case 'q': case 'Q':	/* aircraft on/off (Q beside W: ships) */
			cfg.aircraft = !cfg.aircraft;
			if (!cfg.aircraft) {
				sel_hex = 0;
				follow = 0;
			} else {
				last_fetch = 0;	/* fetch now */
			}
			rebuild_sorted();
			cfg_changed();
			say(cfg.aircraft ? "Aircraft: on" : "Aircraft: off");
			break;
		case 'w': case 'W':
			cfg.ships = (cfg.ships + 1) % 3;
			if (!cfg.ships)
				sel_ship = 0;
			ships_fetch = 0;
			cfg_changed();
			say(cfg.ships == 0 ? "Ships: off" : cfg.ships == 1 ? "Ships: moving only" : "Ships: all");
			break;
		case 'f': case 'F':
			if (selected()) {
				follow = !follow;
				say(follow ? "Following" : "Not following");
			}
			break;
		case 'h': case 'H':
			if (mods & KM_SHIFT) {	/* home here, for now */
				if (!temp_home) {
					real_lat = cfg.lat;
					real_lon = cfg.lon;
					real_have = cfg.have_home;
					snprintf(real_how, sizeof(real_how), "%s", cfg.home_how);
				}
				temp_home = 1;
				cfg.lat = view_lat;
				cfg.lon = view_lon;
				cfg.have_home = 1;
				say("Home here for now (H: back)");
			} else if (temp_home) {	/* back to the real one */
				temp_home = 0;
				cfg.lat = real_lat;
				cfg.lon = real_lon;
				cfg.have_home = real_have;
				snprintf(cfg.home_how, sizeof(cfg.home_how), "%s", real_how);
				say("Back home");
			}
			if (cfg.have_home) {
				view_lat = cfg.lat;
				view_lon = cfg.lon;
			}
			follow = 0;
			sweep_last = -1;
			/* fetch around it now; distances from it */
			adsb_measure(&tab, cfg.lat, cfg.lon);
			ships_measure(&ships, cfg.lat, cfg.lon);	/* nearest first from here at once */
			rebuild_sorted();
			last_fetch = 0;	/* now, unless the source asked us to wait */
			ships_fetch = 0;
			break;
		case 'l': case 'L':
			screen = S_LIST;
			/* Shift+L, or a ship selected: the ship list */
			list_ships = (mods & KM_SHIFT) || sel_ship_p();
			list_sel = list_top = 0;
			if (list_ships) {
				static int idx[SHIPS_MAX];
				int n = ships_sorted(idx);
				for (int i = 0; i < n; i++)
					if (ships.s[idx[i]].mmsi == sel_ship)
						list_sel = i;
			} else {
				for (int i = 0; i < nsorted; i++)
					if (tab.ac[sorted[i]].hex == sel_hex)
						list_sel = i;
			}
			break;
		case 'g': case 'G': screen = S_LOCATE; loc_menu = 0; loc_msg[0] = 0; break;
		case 's': case 'S': screen = S_SETTINGS; break;
		case 'm': cycle_map(); break;
		case 'c': case 'C':
			cfg.colour = !cfg.colour;
			cfg_changed();
			say(cfg.colour ? "Colour: kind of aircraft" : "Colour: altitude");
			break;
		case 'k': case 'K':
			cfg.show = (cfg.show + 1) % SHOW_AIRLINE;	/* the airline is chosen in Settings */
			rebuild_sorted();
			cfg_changed();
			{
				char m[40];
				snprintf(m, sizeof(m), "Show: %s", show_name[cfg.show]);
				say(m);
			}
			break;
		case 'a': case 'A':
			cfg.labels = (cfg.labels + 1) % 3;
			cfg_changed();
			say(cfg.labels == 0 ? "Labels: all" : cfg.labels == 1 ? "Labels: selected" : "Labels: off");
			break;
		case ' ': last_fetch = 0; break;
		case '?': case '/': case K_F1: screen = S_HELP; break;
		}
		break;
	case S_LIST:
		if (k == K_TAB) {	/* aircraft <-> ships */
			list_ships = !list_ships;
			list_sel = list_top = 0;
			break;
		}
		if (list_ships) {
			static int idx[SHIPS_MAX];
			int n = ships_sorted(idx);
			switch (k) {
			case K_UP: list_sel--; break;
			case K_DOWN: list_sel++; break;
			case K_PGUP: list_sel -= 10; break;
			case K_PGDN: list_sel += 10; break;
			case K_ENTER: case 'm': case 'M':
				if (list_sel >= 0 && list_sel < n) {
					ship_t *sh = &ships.s[idx[list_sel]];
					sel_ship = sh->mmsi;
					sel_hex = 0;
					follow = 0;
					if (k == K_ENTER) {
						screen = S_SHIP;
					} else {
						view_lat = sh->lat;
						view_lon = sh->lon;
						screen = S_MAP;
					}
				}
				break;
			case 'w': case 'W':
				if (!cfg.ships) {
					cfg.ships = 1;
					ships_fetch = 0;
					cfg_changed();
				}
				break;
			case K_ESC: case 'l': case 'L': screen = S_MAP; break;
			}
			break;
		}
		switch (k) {
		case K_UP: list_sel--; break;
		case K_DOWN: list_sel++; break;
		case K_PGUP: list_sel -= 10; break;
		case K_PGDN: list_sel += 10; break;
		case K_ENTER:
			if (list_sel >= 0 && list_sel < nsorted) {
				sel_hex = tab.ac[sorted[list_sel]].hex;
				open_detail();
			}
			break;
		case 'm': case 'M':
			if (list_sel >= 0 && list_sel < nsorted) {
				ac_t *a = &tab.ac[sorted[list_sel]];
				sel_hex = a->hex;
				if (a->has_pos) {
					view_lat = a->lat;
					view_lon = a->lon;
				}
				screen = S_MAP;
			}
			break;
		case 'q': case 'Q':
			if (!cfg.aircraft) {
				cfg.aircraft = 1;
				last_fetch = 0;
				rebuild_sorted();
				cfg_changed();
			}
			break;
		case K_ESC: case 'l': case 'L': screen = S_MAP; break;
		}
		break;
	case S_DETAIL:
		switch (k) {
		case K_ESC: case K_ENTER: screen = S_MAP; break;
		case 'f': case 'F': follow = 1; screen = S_MAP; break;
		case K_TAB: select_step(mods & KM_SHIFT ? -1 : 1); open_detail(); break;
		}
		break;
	case S_SHIP:
		switch (k) {
		case K_ESC: case K_ENTER: screen = S_MAP; break;
		case 'b': case 'B': case K_TAB: ship_step(mods & KM_SHIFT ? -1 : 1); break;
		}
		break;
	case S_HELP:
		screen = S_MAP;
		break;
	case S_SETTINGS:
		if (key_edit) {
			if (k == K_ESC) {
				key_edit = 0;
			} else if (k == K_ENTER && key_edit == 2) {
				for (char *c = key_buf; *c; c++)
					*c = (char)toupper((unsigned char)*c);
				if (key_n >= 2 && key_n <= 3) {
					snprintf(cfg.show_al, sizeof(cfg.show_al), "%s", key_buf);
					cfg.show = SHOW_AIRLINE;
				} else {
					cfg.show = SHOW_ALL;
				}
				key_edit = 0;
				rebuild_sorted();
				cfg_changed();
			} else if (k == K_ENTER) {
				snprintf(cfg.lol_key, sizeof(cfg.lol_key), "%s", key_buf);
				key_edit = 0;
				ac_hold_until = 0;	/* a new key: try again now */
				if (cfg.source == SRC_ADSBLOL)
					last_fetch = 0;
				cfg_changed();
				say(cfg.lol_key[0] ? "Key saved" : "Key removed");
			} else if (k == K_BS) {
				if (key_n > 0)
					key_buf[--key_n] = 0;
			} else if (k > 32 && k < 127 && key_n < (key_edit == 2 ? 3 : (int)sizeof(key_buf) - 1)) {
				key_buf[key_n++] = (char)k;
				key_buf[key_n] = 0;
			}
			break;
		}
		if (set_row == SET_SHOW && k == K_ENTER && cfg.show == SHOW_AIRLINE) {
			key_n = snprintf(key_buf, sizeof(key_buf), "%s", cfg.show_al);
			key_edit = 2;
			break;
		}
		if (set_row == SET_CLEAR && (k == K_ENTER || k == K_RIGHT)) {
			if (!clear_armed) {
				clear_armed = 1;
			} else {
				clear_armed = 0;
				cache_clear_now();
			}
			break;
		}
		clear_armed = 0;
		if (set_row == SET_LOLKEY && k == K_ENTER) {
			key_n = snprintf(key_buf, sizeof(key_buf), "%s", cfg.lol_key);
			key_edit = 1;
			break;
		}
		switch (k) {
		case K_UP: set_row = (set_row + SET_COUNT - 1) % SET_COUNT; break;
		case K_DOWN: set_row = (set_row + 1) % SET_COUNT; break;
		case K_LEFT: change_setting(-1); break;
		case K_RIGHT: case K_ENTER: case ' ': change_setting(1); break;
		case K_ESC: case 's': case 'S': screen = S_MAP; break;
		}
		break;
	case S_LOCATE:
		if (loc_menu == 1) {
			if (k == K_ESC) {
				loc_menu = 0;
			} else if (k == K_ENTER) {
				locate_typed();
			} else if (k == K_BS) {
				if (edit_n > 0)
					edit[--edit_n] = 0;
			} else if (k >= 32 && k < 127 && edit_n < (int)sizeof(edit) - 1) {
				edit[edit_n++] = (char)k;
				edit[edit_n] = 0;
			}
			break;
		}
		switch (k) {
		case '1':
			loc_menu = 1;
			loc_msg[0] = 0;
			if (cfg.have_home && !edit_n)
				edit_n = snprintf(edit, sizeof(edit), "%.5f, %.5f", cfg.lat, cfg.lon);
			break;
		case '2': wifi_locate_start(); break;
		case '3': ip_locate(); break;
		case '4': set_home(view_lat, view_lon, "map"); break;
		case K_ESC: case 'g': case 'G': screen = S_MAP; break;
		}
		break;
	}
}

/* ------------------------------------------------------------------ */

void app_init(void)
{
	if (!cfg_load())
		cfg_changed();	/* no settings file: write one (aircraft on, home Gatwick until set) */
	if (adsb_init(&tab, cfg.max_ac) == 0)
		sorted = malloc(sizeof(int) * (size_t)tab.max);
	if (!sorted)
		app_message("PicoRadar", "Out of memory", "Lower max_aircraft in /PICORADAR/PICORADAR.CFG");
	nmaps = maps_scan(maps, MAPS_MAX);
	cache_doing = "Checking the map cache";
	cache_tiles = cache_count(cache_progress);
	cache_check();	/* over the limit (it may have been lowered): trim now */
	/* CARTO's DARK and LIGHT went (they want a key): back to the default */
	if (!strcmp(cfg.map, "DARK") || !strcmp(cfg.map, "LIGHT")) {
		snprintf(cfg.map, sizeof(cfg.map), "OSM");
		cfg_changed();
	}
	cur_map = nmaps ? 0 : -1;
	for (int i = 0; i < nmaps; i++)
		if (!strcmp(cfg.map, maps[i].dir))
			cur_map = i;
	if (!strcmp(cfg.map, "none"))
		cur_map = -1;
	if (cfg.have_home) {
		view_lat = cfg.lat;
		view_lon = cfg.lon;
	} else {	/* somewhere to start: central England */
		view_lat = 52.5;
		view_lon = -1.5;
		cfg.zoom = cfg.zoom > 7 ? 7 : cfg.zoom;
	}
	if (!cfg.ssid[0])
		net_start(NULL, NULL, NULL);
	else
		net_start(cfg.ssid, cfg.pass, cfg.country);
	if (!cfg.have_home) {
		screen = S_LOCATE;
		snprintf(loc_msg, sizeof(loc_msg), "No home yet: choose 1-4");
	} else if (home_default) {
		say("Home: Gatwick for now (G to set yours)");
	}
	dirty = 1;
}

void app_step(void)
{
	static uint32_t last_draw, last_tick;
	static int auto_located;
	plat_event_t e;
	uint32_t now = plat_ms();

	net_poll();
	while (plat_poll(&e))
		key(e.key, e.mods);

	/* the running request */
	if (job != J_NONE) {
		int r = http_poll();
		if (r == HTTP_DONE || r == HTTP_FAIL)
			job_done(r == HTTP_DONE);
	}
	if (loc_state == 1)
		wifi_locate_poll();

	if (net_state() == NET_UP && job == J_NONE && !loc_state) {
		/* first start without a home: try a Wi-Fi fix once */
		if ((!cfg.have_home || (home_default && !temp_home)) && !auto_located) {
			auto_located = 1;
			wifi_locate_start();	/* a fix replaces the Gatwick default; if not, Gatwick stays */
		} else if (screen == S_DETAIL && det.route_state == 0 && det.cs[0]) {
			fetch_route();
		} else if (screen == S_DETAIL && det.info_state == 0 && !(det.hex >> 24)) {
			fetch_info();
		} else {
			/* map tiles come in bursts on one connection: aircraft updates
			 * wait a little longer while the screen fills in */
			int tiles = screen == S_MAP && cfg.view == VIEW_MAP && maps_wanting() > 0;
			uint32_t due = (uint32_t)refresh_s() * (tiles ? 2500 : 1000);
			int held = ac_hold_until && (int32_t)(ac_hold_until - now) > 0;
			/* failing: back off, doubling each time, up to 5 minutes */
			if (ac_fails) {
				uint32_t b = due << (ac_fails > 6 ? 6 : ac_fails);
				due = b > 300000 ? 300000 : b;
			}
			/* never faster than one request every 2 s, however it's
			 * asked for (Space, Shift+H, settings): adsb.fi allows 1 a second */
			if (ac_last_req && now - ac_last_req < 2000)
				held = 1;
			if (cfg.aircraft && !held && (!last_fetch || now - last_fetch >= due)) {
				if (cfg.have_home || screen == S_MAP)
					fetch_aircraft();
			} else if (cfg.ships && (cfg.have_home || screen == S_MAP) &&
				   (!ships_fetch || (int32_t)(now - ships_fetch) >= (cfg.ships == 2 ? 60000 : 10000))) {
				fetch_ships();	/* moving only: every 10 s (a small reply, 6 a minute against
						 * the 20 allowed); all: every 60 s (a much bigger reply) */
			} else if (tiles) {
				fetch_tile();
			}
		}
	}
	/* settings written a few seconds after the last change */
	if (cfg_dirty && now - cfg_dirty_at > 5000 && job == J_NONE)
		cfg_save();

	if (now - last_tick >= 1000) {	/* the "seconds ago" and blinking bits */
		last_tick = now;
		if (screen == S_MAP || screen == S_LOCATE)
			dirty = 1;
	}
	if (((screen == S_LOCATE && loc_menu == 1) || (screen == S_SETTINGS && key_edit)) &&
	    now - last_draw > 500)
		dirty = 1;
	if (screen == S_MAP && cfg.view == VIEW_RADAR)
		dirty = 1;	/* the sweep never stops */
	if (dirty && now - last_draw >= (screen == S_MAP && cfg.view == VIEW_RADAR ? 40u : 60u)) {
		dirty = 0;
		last_draw = now;
		draw();
	}
}
