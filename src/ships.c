/*
 * PicoRadar - ships from AIS (see ships.h)
 * Licence: 0BSD (see COPYING).
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include "ships.h"
#include "json.h"
#include "geo.h"

int ships_init(ship_table_t *t)
{
	if (t->s)
		return 0;
	t->s = calloc(SHIPS_MAX, sizeof(ship_t));
	t->tr = calloc(SHIP_TRAILS, sizeof(ship_trail_t));	/* 16 KB; no wakes if it can't */
	t->n = 0;
	return t->s ? 0 : -1;
}

ship_t *ships_find(ship_table_t *t, uint32_t mmsi)
{
	for (int i = 0; i < t->n; i++)
		if (t->s[i].mmsi == mmsi)
			return &t->s[i];
	return NULL;
}

int ships_moving(const ship_t *s)
{
	return s->sog10 >= 5 && s->nav != 1 && s->nav != 5;	/* not at anchor or moored */
}

void ships_measure(ship_table_t *t, double lat, double lon)
{
	t->home_lat = lat;
	t->home_lon = lon;
	for (int i = 0; t->s && i < t->n; i++) {
		ship_t *s = &t->s[i];
		s->dist_nm = (float)geo_dist_nm(lat, lon, s->lat, s->lon);
		s->brg = (float)geo_bearing(lat, lon, s->lat, s->lon);
	}
}

void ships_begin(ship_parser_t *p, ship_table_t *t)
{
	memset(p, 0, sizeof(*p));
	p->t = t;
	t->dropped = 0;
	for (int i = 0; i < t->n; i++)
		t->s[i].seen = 0;
}

static void cut(char *dst, int max, const char *src)
{
	int n = (int)strlen(src);
	while (*src == ' ')
		src++, n--;
	while (n > 0 && (src[n - 1] == ' ' || src[n - 1] == '@'))	/* AIS pads with @ */
		n--;
	if (n > max - 1)
		n = max - 1;
	if (n < 0)
		n = 0;
	memcpy(dst, src, (size_t)n);
	dst[n] = 0;
}

/* "2026-12-15T21:40:02Z" as seconds since 2000 (0 if not that shape) */
static uint32_t iso_secs(const char *v)
{
	int y, mo, d, h, mi, se;
	long days;
	if (sscanf(v, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &se) != 6 || y < 2000)
		return 0;
	/* days from civil (Howard Hinnant's method), from 2000-03-01 */
	y -= mo <= 2;
	{
		long era = y / 400, yoe = y - era * 400;
		long doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
		long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
		days = era * 146097 + doe - 730425;
	}
	return (uint32_t)(days * 86400 + h * 3600 + mi * 60 + se);
}

/* a string member, or "" for null or missing */
static const char *str(const char *js, int len, const char *path, char *v, int vmax)
{
	if (json_get(js, len, path, v, vmax) != JT_STRING)
		v[0] = 0;
	return v;
}

/* one feature: {"geometry":{"coordinates":[lon,lat]...},"id":...,"properties":{...}} */
static void feature(ship_parser_t *p)
{
	const char *js = p->buf;
	int len = p->bufn, f1, f2, f;
	char v[32];
	ship_t n, *s;
	ship_table_t *t = p->t;
	double lon = json_num(js, len, "geometry.coordinates.0", &f1);
	double lat = json_num(js, len, "geometry.coordinates.1", &f2);
	uint32_t mmsi = (uint32_t)json_num(js, len, "properties.mmsi", &f);
	if (!f || !f1 || !f2)
		return;
	if (json_get(js, len, "properties.kind", v, sizeof(v)) == JT_STRING && strcmp(v, "vessel"))
		return;		/* buoys, base stations: not ships */
	memset(&n, 0, sizeof(n));
	n.mmsi = mmsi;
	n.lat = (float)lat;
	n.lon = (float)lon;
	str(js, len, "properties.name", v, sizeof(v));
	cut(n.name, sizeof(n.name), v);
	str(js, len, "properties.callsign", v, sizeof(v));
	cut(n.callsign, sizeof(n.callsign), v);
	str(js, len, "properties.destination", v, sizeof(v));
	cut(n.dest, sizeof(n.dest), v);
	str(js, len, "properties.eta", v, sizeof(v));
	cut(n.eta, sizeof(n.eta), v);
	str(js, len, "properties.flag", v, sizeof(v));
	cut(n.flag, sizeof(n.flag), v);
	str(js, len, "properties.class", v, sizeof(v));
	n.cls = (v[0] == 'A' || v[0] == 'B') && !v[1] ? v[0] : 0;
	if (!n.cls) {	/* from the message type: 18, 19 and 24 are class B's */
		int mt = json_get(js, len, "properties.msg_type", v, sizeof(v));
		if (mt == JT_NUMBER) {
			int m = atoi(v);
			n.cls = m == 18 || m == 19 || m == 24 ? 'B' : m >= 1 && m <= 5 ? 'A' : 0;
		} else if (mt == JT_STRING) {	/* by name, as aisstream names them */
			n.cls = strstr(v, "ClassB") || !strcmp(v, "StaticDataReport") ? 'B' :
				!strcmp(v, "PositionReport") || !strcmp(v, "ShipStaticData") ? 'A' : 0;
		}
	}
	n.type = (uint8_t)json_num(js, len, "properties.type", &f);
	{
		double d = json_num(js, len, "properties.nav_status", &f);
		n.nav = f ? (uint8_t)d : 15;
		d = json_num(js, len, "properties.sog", &f);
		n.sog10 = f && d < 102.2 ? (int16_t)lround(d * 10) : -1;
		d = json_num(js, len, "properties.cog", &f);
		n.cog = f && d < 360 ? (int16_t)lround(d) : -1;
		d = json_num(js, len, "properties.heading", &f);
		n.heading = f && d < 360 ? (int16_t)lround(d) : -1;
		d = json_num(js, len, "properties.length", &f);
		n.length = f ? (int16_t)d : 0;
	}
	n.when = iso_secs(str(js, len, "properties.seen", v, sizeof(v)));
	n.dist_nm = (float)geo_dist_nm(t->home_lat, t->home_lon, lat, lon);
	n.brg = (float)geo_bearing(t->home_lat, t->home_lon, lat, lon);
	n.seen = 1;

	s = ships_find(t, mmsi);
	if (!s) {
		if (t->n < SHIPS_MAX) {
			s = &t->s[t->n++];
			memset(s, 0, sizeof(*s));
		} else {	/* full: a nearer one takes the farthest one's place */
			ship_t *far = NULL;
			for (int i = 0; i < t->n; i++)
				if (!far || t->s[i].dist_nm > far->dist_nm)
					far = &t->s[i];
			t->dropped++;
			if (!far || far->dist_nm <= n.dist_nm)
				return;
			s = far;
			memset(s, 0, sizeof(*s));
		}
	}
	/* the feed merges several networks, and one can be behind another: a
	 * report older than the one we have would move the ship backwards, so
	 * keep the newer position (and course and speed with it) */
	if (s->mmsi == mmsi && s->when && n.when && n.when < s->when) {
		n.lat = s->lat;
		n.lon = s->lon;
		n.sog10 = s->sog10;
		n.cog = s->cog;
		n.heading = s->heading;
		n.when = s->when;
		n.dist_nm = s->dist_nm;
		n.brg = s->brg;
	}
	/* keep the radar's paints; the rest is new */
	n.pn = s->pn;
	memcpy(n.plat, s->plat, sizeof(n.plat));
	memcpy(n.plon, s->plon, sizeof(n.plon));
	memcpy(n.pms, s->pms, sizeof(n.pms));
	if (!n.name[0] && s->mmsi == mmsi)	/* a position report: no static data in it */
		memcpy(n.name, s->name, sizeof(n.name));
	if (!n.dest[0] && s->mmsi == mmsi)
		memcpy(n.dest, s->dest, sizeof(n.dest));
	if (!n.type && s->mmsi == mmsi)
		n.type = s->type;
	if (!n.length && s->mmsi == mmsi)
		n.length = s->length;
	if (!n.cls && s->mmsi == mmsi)
		n.cls = s->cls;
	*s = n;
	p->count++;
}

void ships_feed(ship_parser_t *p, const char *data, int len)
{
	for (int i = 0; i < len; i++) {
		char c = data[i];
		if (p->obj) {
			if ((size_t)p->bufn < sizeof(p->buf) - 2)
				p->buf[p->bufn++] = c;
			else
				p->overflow = 1;
		}
		if (p->in_str) {
			if (p->esc)
				p->esc = 0;
			else if (c == '\\')
				p->esc = 1;
			else if (c == '"') {
				p->in_str = 0;
				if (p->str_d1)
					p->last[p->lastn] = 0;
			} else if (p->str_d1 && p->lastn < (int)sizeof(p->last) - 1)
				p->last[p->lastn++] = c;
			continue;
		}
		switch (c) {
		case '"':
			p->in_str = 1;
			p->str_d1 = p->depth == 1;
			if (p->str_d1)
				p->lastn = 0;
			break;
		case '{':
			if (p->arr && p->depth == 2 && !p->obj) {
				p->obj = 1;
				p->bufn = 0;
				p->overflow = 0;
				p->buf[p->bufn++] = '{';
			}
			p->depth++;
			break;
		case '[':
			if (p->depth == 1 && !p->arr && !strcmp(p->last, "features"))
				p->arr = 1;
			p->depth++;
			break;
		case '}':
		case ']':
			p->depth--;
			if (p->obj && p->depth == 2 && c == '}') {
				p->obj = 0;
				if (!p->overflow)	/* a cut-short feature can't be trusted: skip it */
					feature(p);
			} else if (p->arr && p->depth == 1) {
				p->arr = 0;
			}
			break;
		}
	}
}

static ship_trail_t *trail_of(const ship_table_t *t, uint32_t mmsi)
{
	for (int i = 0; t->tr && i < SHIP_TRAILS; i++)
		if (t->tr[i].mmsi == mmsi)
			return &t->tr[i];
	return NULL;
}

int ships_trail_n(const ship_table_t *t, uint32_t mmsi)
{
	const ship_trail_t *w = trail_of(t, mmsi);
	return w ? w->n : 0;
}

void ships_trail(const ship_table_t *t, uint32_t mmsi, int i, float *lat, float *lon)
{
	const ship_trail_t *w = trail_of(t, mmsi);
	int k;
	if (!w || i < 0 || i >= w->n) {
		*lat = *lon = 0;
		return;
	}
	k = (w->head - w->n + i + 2 * SHIP_TRAIL_N) % SHIP_TRAIL_N;
	*lat = w->lat[k];
	*lon = w->lon[k];
}

/* after an update: a point for each moving ship that has gone 50 m or more;
 * wakes of ships gone free their slots, and a nearer moving ship takes the
 * farthest one's slot when they're all in use */
static void wakes(ship_table_t *t)
{
	if (!t->tr)
		return;
	for (int i = 0; i < SHIP_TRAILS; i++)	/* gone: free */
		if (t->tr[i].mmsi && !ships_find(t, t->tr[i].mmsi))
			t->tr[i].mmsi = 0;
	for (int i = 0; i < t->n; i++) {
		ship_t *s = &t->s[i];
		ship_trail_t *w = trail_of(t, s->mmsi);
		if (!w) {
			if (!ships_moving(s))
				continue;
			for (int k = 0; k < SHIP_TRAILS && !w; k++)
				if (!t->tr[k].mmsi)
					w = &t->tr[k];
			if (!w) {	/* all in use: the farthest one's, if this is nearer */
				float far = -1;
				for (int k = 0; k < SHIP_TRAILS; k++) {
					ship_t *o = ships_find(t, t->tr[k].mmsi);
					if (o && o->dist_nm > far) {
						far = o->dist_nm;
						w = &t->tr[k];
					}
				}
				if (!w || far <= s->dist_nm)
					continue;
			}
			memset(w, 0, sizeof(*w));
			w->mmsi = s->mmsi;
		}
		if (w->n) {	/* only when it has moved */
			int last = (w->head + SHIP_TRAIL_N - 1) % SHIP_TRAIL_N;
			if (geo_dist_nm(w->lat[last], w->lon[last], s->lat, s->lon) < 0.054)	/* 100 m: longer wakes at 10 s updates */
				continue;
		}
		w->lat[w->head] = s->lat;
		w->lon[w->head] = s->lon;
		w->head = (uint8_t)((w->head + 1) % SHIP_TRAIL_N);
		if (w->n < SHIP_TRAIL_N)
			w->n++;
	}
}

void ships_end(ship_parser_t *p, int ok)
{
	ship_table_t *t = p->t;
	int j = 0;
	if (!ok) {
		for (int i = 0; i < t->n; i++)
			t->s[i].seen = 1;
		return;
	}
	for (int i = 0; i < t->n; i++)
		if (t->s[i].seen) {
			if (i != j)
				t->s[j] = t->s[i];
			j++;
		}
	t->n = j;
	wakes(t);
}

int ship_kind(const ship_t *s)
{
	int t = s->type;
	if (t >= 70 && t <= 79) return SK_CARGO;
	if (t >= 80 && t <= 89) return SK_TANKER;
	if (t >= 60 && t <= 69) return SK_PASSENGER;
	if (t == 30) return SK_FISHING;
	if (t == 36 || t == 37) return SK_LEISURE;
	if (t >= 40 && t <= 49) return SK_FAST;
	if (t == 35) return SK_MILITARY;
	if ((t >= 31 && t <= 34) || (t >= 50 && t <= 59)) return SK_SERVICE;
	return SK_OTHER;
}

const char *ship_type_name(int t)
{
	if (t >= 70 && t <= 79) return "cargo";
	if (t >= 80 && t <= 89) return "tanker";
	if (t >= 60 && t <= 69) return "passenger";
	if (t >= 40 && t <= 49) return "high speed craft";
	if (t >= 20 && t <= 29) return "wing in ground";
	if (t >= 90 && t <= 99) return "other";
	switch (t) {
	case 30: return "fishing";
	case 31: case 32: return "towing";
	case 33: return "dredging";
	case 34: return "diving";
	case 35: return "military";
	case 36: return "sailing";
	case 37: return "pleasure craft";
	case 50: return "pilot";
	case 51: return "search and rescue";
	case 52: return "tug";
	case 53: return "port tender";
	case 54: return "anti-pollution";
	case 55: return "law enforcement";
	case 58: return "medical";
	}
	return "unknown type";
}

const char *ship_nav_name(int nav)
{
	static const char *const n[] = { "under way", "at anchor", "not under command", "restricted",
					 "constrained by draught", "moored", "aground", "fishing",
					 "under sail" };
	return nav >= 0 && nav <= 8 ? n[nav] : "";
}
