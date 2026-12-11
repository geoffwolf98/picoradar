/*
 * PicoRadar - streaming aircraft list parser and table
 * Licence: 0BSD (see COPYING).
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "adsb.h"
#include "json.h"
#include "geo.h"

/* the paths: a pool shared by the nearest aircraft.  Offsets from (ref)
 * in 1/5000 degree (about 20 m) and altitude in 500 ft steps (-1 ground,
 * -2 unknown): 5 bytes a point. */
typedef struct path {
	float ref_lat, ref_lon;
	uint8_t n, used;
	int8_t alt[AC_TRAIL];
	int16_t dy[AC_TRAIL], dx[AC_TRAIL];
} path_t;
static path_t pool[PATH_SLOTS];

static void path_free(ac_t *a)
{
	if (a->path >= 0)
		pool[a->path].used = 0;
	a->path = -1;
}

int adsb_init(ac_table_t *t, int max)
{
	memset(t, 0, sizeof(*t));
	if (max < 50)
		max = 50;
	if (max > AC_MAX_LIMIT)
		max = AC_MAX_LIMIT;
	t->ac = calloc((size_t)max, sizeof(ac_t));
	while (!t->ac && max > 50) {	/* not enough RAM: fewer */
		max -= 50;
		t->ac = calloc((size_t)max, sizeof(ac_t));
	}
	t->max = t->ac ? max : 0;
	memset(pool, 0, sizeof(pool));
	return t->ac ? 0 : -1;
}

int adsb_trail_n(const ac_t *a)
{
	return a->path >= 0 ? pool[a->path].n : 0;
}

void adsb_begin(adsb_parser_t *p, ac_table_t *t)
{
	memset(p, 0, sizeof(*p));
	p->t = t;
	t->dropped = 0;
	for (int i = 0; i < t->n; i++)
		t->ac[i].seen = 0;
}

static void copy_trim(char *dst, int max, const char *src)
{
	int n;
	while (*src == ' ')
		src++;
	n = (int)strlen(src);
	while (n > 0 && src[n - 1] == ' ')
		n--;
	if (n > max - 1)
		n = max - 1;
	memcpy(dst, src, (size_t)n);
	dst[n] = 0;
}

typedef struct tmp {
	ac_t a;
	int have_hex, have_lat, have_lon, have_alt;
	double lat, lon;
	int alt_geom, have_geom;
	int heading, have_track;
	int emerg;
} tmp_t;

static void member(void *arg, const char *k, int type, const char *v)
{
	tmp_t *t = arg;
	ac_t *a = &t->a;
	double d = type == JT_NUMBER ? strtod(v, NULL) : 0;
	switch (k[0]) {
	case 'h':
		if (!strcmp(k, "hex") && type == JT_STRING) {
			const char *h = v;
			uint32_t flag = 0;
			if (*h == '~') {
				h++;
				flag = 1u << 24;
			}
			a->hex = (uint32_t)strtoul(h, NULL, 16) | flag;
			t->have_hex = 1;
		}
		break;
	case 'f':
		if (!strcmp(k, "flight") && type == JT_STRING)
			copy_trim(a->flight, sizeof(a->flight), v);
		break;
	case 'r':
		if (!strcmp(k, "r") && type == JT_STRING)
			copy_trim(a->reg, sizeof(a->reg), v);
		break;
	case 't':
		if (!strcmp(k, "t") && type == JT_STRING)
			copy_trim(a->type, sizeof(a->type), v);
		else if (!strcmp(k, "track") && type == JT_NUMBER) {
			a->track = (int16_t)lround(d);
			t->have_track = 1;
		} else if (!strcmp(k, "true_heading") && type == JT_NUMBER)
			t->heading = (int)lround(d);
		break;
	case 'd':
		if (!strcmp(k, "dbFlags") && type == JT_NUMBER)
			a->military = ((int)d & 1) != 0;
		break;
	case 's':
		if (!strcmp(k, "squawk") && type == JT_STRING)
			copy_trim(a->squawk, sizeof(a->squawk), v);
		break;
	case 'c':
		if (!strcmp(k, "category") && type == JT_STRING)
			copy_trim(a->cat, sizeof(a->cat), v);
		break;
	case 'e':
		if (!strcmp(k, "emergency") && type == JT_STRING && strcmp(v, "none"))
			t->emerg = 1;
		break;
	case 'l':
		if (!strcmp(k, "lat") && type == JT_NUMBER) {
			t->lat = d;
			t->have_lat = 1;
		} else if (!strcmp(k, "lon") && type == JT_NUMBER) {
			t->lon = d;
			t->have_lon = 1;
		}
		break;
	case 'a':
		if (!strcmp(k, "alt_baro")) {
			if (type == JT_NUMBER) {
				a->alt = (int32_t)lround(d);
				t->have_alt = 1;
			} else if (type == JT_STRING && !strcmp(v, "ground")) {
				a->alt = ALT_GROUND;
				t->have_alt = 1;
			}
		} else if (!strcmp(k, "alt_geom") && type == JT_NUMBER) {
			t->alt_geom = (int)lround(d);
			t->have_geom = 1;
		} else if (!strcmp(k, "altitude")) {	/* older dump1090 */
			if (type == JT_NUMBER) {
				a->alt = (int32_t)lround(d);
				t->have_alt = 1;
			} else if (type == JT_STRING && !strcmp(v, "ground")) {
				a->alt = ALT_GROUND;
				t->have_alt = 1;
			}
		}
		break;
	case 'g':
		if (!strcmp(k, "gs") && type == JT_NUMBER)
			a->gs = (int16_t)lround(d);
		else if (!strcmp(k, "geom_rate") && type == JT_NUMBER && a->vrate == 0)
			a->vrate = (int16_t)lround(d);
		break;
	case 'b':
		if (!strcmp(k, "baro_rate") && type == JT_NUMBER)
			a->vrate = (int16_t)lround(d);
		break;
	case 'v':
		if (!strcmp(k, "vert_rate") && type == JT_NUMBER && a->vrate == 0)
			a->vrate = (int16_t)lround(d);
		break;
	}
}

ac_t *adsb_find(ac_table_t *t, uint32_t hex)
{
	for (int i = 0; i < t->n; i++)
		if (t->ac[i].hex == hex)
			return &t->ac[i];
	return NULL;
}

#define TQ 5000.0f	/* path units a degree */

void adsb_trail(const ac_t *a, int i, double *lat, double *lon, int32_t *alt)
{
	const path_t *q = &pool[a->path];
	*lat = q->ref_lat + q->dy[i] / (double)TQ;
	*lon = q->ref_lon + q->dx[i] / (double)TQ;
	*alt = q->alt[i] == -1 ? ALT_GROUND : q->alt[i] == -2 ? ALT_NONE : q->alt[i] * 500;
}

/* a path slot for a: a free one, else the farthest aircraft's if a is nearer */
static int path_get(ac_table_t *t, ac_t *a)
{
	ac_t *far = NULL;
	for (int i = 0; i < PATH_SLOTS; i++)
		if (!pool[i].used) {
			memset(&pool[i], 0, sizeof(pool[i]));
			pool[i].used = 1;
			return a->path = (int16_t)i;
		}
	for (int i = 0; i < t->n; i++)
		if (t->ac[i].path >= 0 && (!far || t->ac[i].dist_nm > far->dist_nm))
			far = &t->ac[i];
	if (!far || far->dist_nm <= a->dist_nm)
		return -1;
	a->path = far->path;
	far->path = -1;
	memset(&pool[a->path], 0, sizeof(pool[0]));
	pool[a->path].used = 1;
	return a->path;
}

/* it moved: keep where it was (the old position) on its path, if far
 * enough from the last point kept (so the points cover a longer time) */
static void trail_add(ac_table_t *t, ac_t *a, int32_t alt)
{
	float dy, dx;
	path_t *q;
	if (a->path < 0 && path_get(t, a) < 0)
		return;
	q = &pool[a->path];
	if (q->n) {
		dy = (float)(a->lat - (q->ref_lat + q->dy[q->n - 1] / TQ)) * 60.0f;
		dx = (float)(a->lon - (q->ref_lon + q->dx[q->n - 1] / TQ)) * 60.0f * 0.63f;
		if (dx * dx + dy * dy < 0.15f * 0.15f)	/* under 0.15 nm */
			return;
	} else {
		q->ref_lat = a->lat;
		q->ref_lon = a->lon;
	}
	dy = (a->lat - q->ref_lat) * TQ;
	dx = (a->lon - q->ref_lon) * TQ;
	if (dy > 32000 || dy < -32000 || dx > 32000 || dx < -32000) {	/* gone far: start again */
		q->n = 0;
		q->ref_lat = a->lat;
		q->ref_lon = a->lon;
		dy = dx = 0;
	}
	if (q->n == AC_TRAIL) {
		memmove(q->dy, q->dy + 1, sizeof(q->dy[0]) * (AC_TRAIL - 1));
		memmove(q->dx, q->dx + 1, sizeof(q->dx[0]) * (AC_TRAIL - 1));
		memmove(q->alt, q->alt + 1, AC_TRAIL - 1);
		q->n--;
	}
	q->dy[q->n] = (int16_t)lroundf(dy);
	q->dx[q->n] = (int16_t)lroundf(dx);
	q->alt[q->n] = (int8_t)(alt == ALT_GROUND ? -1 : alt == ALT_NONE ? -2 :
			      alt < 0 ? 0 : alt / 500 > 127 ? 127 : alt / 500);
	q->n++;
}

static void merge(adsb_parser_t *p, tmp_t *t)
{
	ac_table_t *tab = p->t;
	ac_t *a = adsb_find(tab, t->a.hex);
	ac_t *n = &t->a;
	if (!a) {
		float d = t->have_lat && t->have_lon ?
			  (float)geo_dist_nm(tab->home_lat, tab->home_lon, t->lat, t->lon) : 1e9f;
		if (tab->n >= tab->max) {
			/* full: it takes the farthest one's place if it is nearer */
			ac_t *far = NULL;
			for (int i = 0; i < tab->n; i++)
				if (!far || tab->ac[i].dist_nm > far->dist_nm)
					far = &tab->ac[i];
			tab->dropped++;
			if (!far || far->dist_nm <= d)
				return;
			path_free(far);
			a = far;
		} else {
			a = &tab->ac[tab->n++];
		}
		memset(a, 0, sizeof(*a));
		a->hex = n->hex;
		a->path = -1;
		a->dist_nm = d;
	}
	memcpy(a->flight, n->flight, sizeof(a->flight));
	if (n->reg[0])
		memcpy(a->reg, n->reg, sizeof(a->reg));
	if (n->type[0])
		memcpy(a->type, n->type, sizeof(a->type));
	memcpy(a->squawk, n->squawk, sizeof(a->squawk));
	memcpy(a->cat, n->cat, sizeof(a->cat));
	int32_t old_alt = a->alt;	/* the altitude at the old position */
	a->alt = t->have_alt ? n->alt : t->have_geom ? t->alt_geom : ALT_NONE;
	a->gs = n->gs;
	a->track = t->have_track ? n->track : t->heading >= 0 ? (int16_t)t->heading : -1;
	a->vrate = n->vrate;
	a->military = n->military;
	a->emergency = t->emerg || !strcmp(n->squawk, "7500") || !strcmp(n->squawk, "7600") ||
		       !strcmp(n->squawk, "7700");
	a->seen = 1;
	if (t->have_lat && t->have_lon) {
		float la = (float)t->lat, lo = (float)t->lon;
		if (!a->has_pos || la != a->lat || lo != a->lon) {
			if (a->has_pos)
				trail_add(tab, a, old_alt);
			a->lat = la;
			a->lon = lo;
			a->dist_nm = (float)geo_dist_nm(tab->home_lat, tab->home_lon, la, lo);
		}
		a->has_pos = 1;
	}
}

static void object_done(adsb_parser_t *p)
{
	tmp_t t;
	if (p->bufn <= 0)
		return;
	memset(&t, 0, sizeof(t));
	t.a.gs = -1;
	t.a.track = -1;
	t.heading = -1;
	if (p->overflow) {	/* cut short: close it so the members before the cut count */
		while (p->bufn > 0 && p->buf[p->bufn - 1] != ',')
			p->bufn--;
		if (p->bufn > 0)
			p->bufn--;
		p->buf[p->bufn++] = '}';
	}
	json_members(p->buf, p->buf + p->bufn, member, &t);
	if (t.have_hex) {
		merge(p, &t);
		p->count++;
	}
}

void adsb_feed(adsb_parser_t *p, const char *data, int len)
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
			if (p->depth == 1 && !p->arr &&
			    (!strcmp(p->last, "ac") || !strcmp(p->last, "aircraft")))
				p->arr = 1;
			p->depth++;
			break;
		case '}':
		case ']':
			p->depth--;
			if (p->obj && p->depth == 2 && c == '}') {
				p->obj = 0;
				object_done(p);
			} else if (p->arr && p->depth == 1) {
				p->arr = 0;
			}
			break;
		}
	}
}

void adsb_end(adsb_parser_t *p, int ok)
{
	ac_table_t *t = p->t;
	int j = 0;
	if (!ok) {
		for (int i = 0; i < t->n; i++)
			t->ac[i].seen = 1;
		return;
	}
	for (int i = 0; i < t->n; i++) {
		if (!t->ac[i].seen) {
			path_free(&t->ac[i]);
			continue;
		}
		if (i != j)
			t->ac[j] = t->ac[i];
		j++;
	}
	t->n = j;
}

void adsb_measure(ac_table_t *t, double hl, double ho)
{
	for (int i = 0; i < t->n; i++) {
		ac_t *a = &t->ac[i];
		if (a->has_pos) {
			a->dist_nm = (float)geo_dist_nm(hl, ho, a->lat, a->lon);
			a->brg = (float)geo_bearing(hl, ho, a->lat, a->lon);
		} else {
			a->dist_nm = 1e9f;
			a->brg = 0;
		}
	}
}

static ac_table_t *sort_t;
static int cmp_dist(const void *x, const void *y)
{
	float a = sort_t->ac[*(const int *)x].dist_nm, b = sort_t->ac[*(const int *)y].dist_nm;
	return a < b ? -1 : a > b;
}

int adsb_sorted(ac_table_t *t, int *idx)
{
	for (int i = 0; i < t->n; i++)
		idx[i] = i;
	sort_t = t;
	qsort(idx, (size_t)t->n, sizeof(int), cmp_dist);
	return t->n;
}
