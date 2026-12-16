/*
 * PicoRadar - ships, from AIS: the vessels in an area from Open Waters AIS
 * (https://ais.openwaters.io/v1/vessels?bbox=..., GeoJSON, no account),
 * parsed as it arrives, nearest kept when there are more than fit.
 * Licence: 0BSD (see COPYING).
 */
#ifndef PR_SHIPS_H
#define PR_SHIPS_H

#include <stdint.h>

#define SHIPS_MAX 300

typedef struct ship {
	uint32_t mmsi;
	char name[21];
	char callsign[8];
	char dest[21];
	char eta[12];
	char flag[3];
	char cls;		/* transponder class 'A' (big, commercial) or 'B' (small craft), 0 unknown */
	uint8_t type;		/* AIS ship type, 0 unknown */
	uint8_t nav;		/* navigational status, 15 unknown */
	int16_t sog10;		/* speed, knots x 10; -1 unknown */
	int16_t cog;		/* course, degrees; -1 unknown */
	int16_t heading;	/* degrees; -1 unknown */
	int16_t length;		/* metres, 0 unknown */
	float lat, lon;
	float dist_nm, brg;	/* from home */
	uint8_t seen;		/* in the latest update */
	uint32_t when;		/* time of its last position report (s, from "seen"), 0 unknown */
	/* radar: where the sweep last painted it */
	uint8_t pn;
	float plat[3], plon[3];
	uint32_t pms[3];
} ship_t;

/* wakes: where moving ships have been, a shared pool given to the nearest */
#define SHIP_TRAILS 64
#define SHIP_TRAIL_N 32
typedef struct ship_trail {
	uint32_t mmsi;		/* 0: free */
	uint8_t n, head;	/* points held; where the next goes (a ring) */
	float lat[SHIP_TRAIL_N], lon[SHIP_TRAIL_N];
} ship_trail_t;

typedef struct ship_table {
	ship_t *s;		/* SHIPS_MAX of them, NULL until ships are switched on */
	ship_trail_t *tr;	/* SHIP_TRAILS of them */
	int n;
	int dropped;
	double home_lat, home_lon;
} ship_table_t;

typedef struct ship_parser {
	ship_table_t *t;
	int depth, in_str, esc;
	int arr, obj;
	char last[16];
	int lastn, str_d1;
	char buf[3072];
	int bufn, overflow;
	int count;
} ship_parser_t;

int ships_init(ship_table_t *t);	/* 0 ok */
void ships_begin(ship_parser_t *p, ship_table_t *t);
void ships_feed(ship_parser_t *p, const char *data, int len);
void ships_end(ship_parser_t *p, int ok);
ship_t *ships_find(ship_table_t *t, uint32_t mmsi);
int ships_moving(const ship_t *s);
/* a ship's wake: points oldest first (n of them), NULL if it has none */
int ships_trail_n(const ship_table_t *t, uint32_t mmsi);
void ships_trail(const ship_table_t *t, uint32_t mmsi, int i, float *lat, float *lon);
/* distances and bearings from a new home (temporary or not) */
void ships_measure(ship_table_t *t, double lat, double lon);	/* faster than half a knot, and not moored */

/* what kind of ship, by its AIS type: a short name and a colour group */
enum { SK_CARGO, SK_TANKER, SK_PASSENGER, SK_FISHING, SK_SERVICE, SK_LEISURE, SK_FAST, SK_MILITARY,
       SK_OTHER };
int ship_kind(const ship_t *s);
const char *ship_type_name(int type);
const char *ship_nav_name(int nav);

#endif
