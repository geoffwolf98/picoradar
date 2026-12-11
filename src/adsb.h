/*
 * PicoRadar - the aircraft list: a streaming parser for readsb style
 * JSON ("ac" or "aircraft" arrays: airplanes.live, adsb.lol, adsb.fi,
 * a local readsb / dump1090 / tar1090), merged into a table that keeps
 * a short trail for each aircraft.
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_ADSB_H
#define PF_ADSB_H

#include <stdint.h>

#define AC_MAX_LIMIT 800	/* the most the table can be set to */
#define AC_TRAIL  48		/* path points kept per aircraft */
#define PATH_SLOTS 160		/* paths kept: the nearest aircraft get them */
#define ALT_GROUND (-100000)
#define ALT_NONE   (-100001)

typedef struct ac {
	uint32_t hex;		/* ICAO 24 bit address (bit 24: not ICAO, "~") */
	char flight[9];		/* callsign, trimmed */
	char reg[10];
	char type[5];		/* ICAO type designator */
	char squawk[5];
	char cat[3];		/* emitter category, "A3" */
	float lat, lon;
	int32_t alt;		/* feet, ALT_GROUND, ALT_NONE */
	int16_t gs;		/* knots, -1 unknown */
	int16_t track;		/* degrees, -1 unknown */
	int16_t vrate;		/* feet a minute */
	uint8_t has_pos;
	uint8_t military;
	uint8_t emergency;	/* 7500 / 7600 / 7700 or the emergency field */
	uint8_t seen;		/* in the latest update */
	int16_t path;		/* its slot in the path pool, -1: none */
	float dist_nm, brg;	/* from home */
	/* radar: where the sweep last painted it, newest first */
	uint8_t pn;
	float plat[3], plon[3];
	uint32_t pms[3];
} ac_t;

typedef struct ac_table {
	ac_t *ac;		/* max of them */
	int n, max;
	int dropped;		/* in the last update, left out (table full, they were farther) */
	double home_lat, home_lon;	/* for "nearest first" when full */
} ac_table_t;

/* the table: room for max aircraft (from the heap); 0 ok */
int adsb_init(ac_table_t *t, int max);

/* the parser: feed bytes as they arrive */
typedef struct adsb_parser {
	ac_table_t *t;
	int depth, in_str, esc;
	int arr;		/* inside the aircraft array */
	int obj;		/* collecting an aircraft object */
	char last[16];		/* the last string at depth 1 (a key) */
	int lastn, str_d1;
	char buf[2600];
	int bufn, overflow;
	int count;		/* aircraft parsed */
} adsb_parser_t;

void adsb_begin(adsb_parser_t *p, ac_table_t *t);
void adsb_feed(adsb_parser_t *p, const char *data, int len);
/* the update finished: drop aircraft not in it.  ok = 0: it failed,
 * keep the table as it was */
void adsb_end(adsb_parser_t *p, int ok);

/* distance (nm) and bearing (degrees) from home for each aircraft */
void adsb_measure(ac_table_t *t, double home_lat, double home_lon);
ac_t *adsb_find(ac_table_t *t, uint32_t hex);
/* the path flown: points kept (0 if it has no path slot), and point i
 * (0: oldest) */
int adsb_trail_n(const ac_t *a);
void adsb_trail(const ac_t *a, int i, double *lat, double *lon, int32_t *alt);
/* indexes sorted by distance (aircraft with a position first) */
int adsb_sorted(ac_table_t *t, int *idx);

#endif
