/*
 * PicoRadar - drawing map tiles from packs, the card cache, and the
 * internet (see tiles.h)
 * Licence: 0BSD (see COPYING).
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "tiles.h"
#include "fb.h"
#include "plat.h"

/* the online sources: no account or key needed for any of them */
static const struct online {
	const char *dir, *name, *url, *attrib;
	int maxz, jpeg, yx;	/* yx: the URL takes z/y/x */
} online[] = {
	{ "OSM", "OpenStreetMap", "https://tile.openstreetmap.org/%d/%ld/%ld.png",
	  "(c) OpenStreetMap contributors", 17, 0, 0 },
	{ "SAT", "Satellite (Esri)",
	  "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/%d/%ld/%ld",
	  "Esri, Maxar, Earthstar Geographics", 17, 1, 1 },
	{ "TOPO", "Topographic (OpenTopoMap)", "https://a.tile.opentopomap.org/%d/%ld/%ld.png",
	  "(c) OpenTopoMap (CC-BY-SA), OpenStreetMap", 17, 0, 0 },
	/* CARTO needs a key since September 2026 (keyless requests get a
	 * tile saying so): Esri's grey canvases are keyless */
	{ "EDARK", "Dark grey (Esri)",
	  "https://server.arcgisonline.com/ArcGIS/rest/services/Canvas/World_Dark_Gray_Base/MapServer/tile/%d/%ld/%ld",
	  "Esri, HERE, Garmin, (c) OpenStreetMap", 16, 1, 1 },
	{ "EGREY", "Light grey (Esri)",
	  "https://server.arcgisonline.com/ArcGIS/rest/services/Canvas/World_Light_Gray_Base/MapServer/tile/%d/%ld/%ld",
	  "Esri, HERE, Garmin, (c) OpenStreetMap", 16, 1, 1 },
};
#define N_ONLINE ((int)(sizeof(online) / sizeof(online[0])))

static uint32_t rd32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void conf_line(const char *txt, const char *key, char *out, int max)
{
	size_t kl = strlen(key);
	const char *s = txt;
	while (s && *s) {
		if (!strncmp(s, key, kl) && s[kl] == '=') {
			int n = 0;
			s += kl + 1;
			while (*s && *s != '\n' && *s != '\r' && n < max - 1)
				out[n++] = *s++;
			out[n] = 0;
			return;
		}
		s = strchr(s, '\n');
		if (s)
			s++;
	}
}

static unsigned pack_zooms(const char *dir)
{
	char path[64];
	unsigned z = 0;
	for (int q = ZOOM_MIN; q <= ZOOM_MAX; q++) {
		void *f;
		snprintf(path, sizeof(path), "/PICORADAR/MAPS/%s/Z%d.PFT", dir, q);
		f = plat_fopen(path);
		if (f) {
			z |= 1u << q;
			plat_fclose(f);
		}
	}
	return z;
}

int maps_scan(mapset_t *out, int max)
{
	char names[MAPS_MAX][16], path[64], info[512];
	int n = plat_list_dirs("/PICORADAR/MAPS", names, MAPS_MAX), k = 0;
	for (int i = 0; i < N_ONLINE && k < max; i++) {
		mapset_t *m = &out[k++];
		memset(m, 0, sizeof(*m));
		snprintf(m->dir, sizeof(m->dir), "%s", online[i].dir);
		snprintf(m->name, sizeof(m->name), "%s", online[i].name);
		snprintf(m->attrib, sizeof(m->attrib), "%s", online[i].attrib);
		m->online = i;
		m->maxz = online[i].maxz;
		m->zooms = pack_zooms(m->dir);
	}
	for (int i = 0; i < n && k < max; i++) {
		mapset_t *m = &out[k];
		int dup = 0;
		for (int j = 0; j < N_ONLINE; j++)
			if (!strcmp(names[i], online[j].dir))
				dup = 1;
		if (dup)
			continue;
		memset(m, 0, sizeof(*m));
		snprintf(m->dir, sizeof(m->dir), "%s", names[i]);
		snprintf(m->name, sizeof(m->name), "%s", names[i]);
		snprintf(path, sizeof(path), "/PICORADAR/MAPS/%s/INFO.TXT", names[i]);
		if (plat_read_file(path, info, sizeof(info)) > 0) {
			conf_line(info, "name", m->name, sizeof(m->name));
			conf_line(info, "attribution", m->attrib, sizeof(m->attrib));
		}
		m->online = -1;
		m->maxz = ZOOM_MAX;
		m->zooms = pack_zooms(m->dir);
		if (m->zooms)
			k++;
	}
	return k;
}

/* ---- pack files: a few kept open ---- */

#define PACKS_OPEN 3
static struct pack {
	void *f;
	char dir[16];
	int z;
	uint32_t x0, y0, nx, ny;
	uint32_t *off;
	uint32_t used;
} pk[PACKS_OPEN];
static uint32_t pk_clock;

static void pack_close(struct pack *p)
{
	if (p->f)
		plat_fclose(p->f);
	free(p->off);
	memset(p, 0, sizeof(*p));
}

void maps_close(void)
{
	for (int i = 0; i < PACKS_OPEN; i++)
		pack_close(&pk[i]);
}

static struct pack *pack_get(const char *dir, int z)
{
	char path[64];
	uint8_t h[24];
	struct pack *p = &pk[0];
	for (int i = 0; i < PACKS_OPEN; i++)
		if (pk[i].f && pk[i].z == z && !strcmp(pk[i].dir, dir)) {
			pk[i].used = ++pk_clock;
			return &pk[i];
		}
	for (int i = 1; i < PACKS_OPEN; i++)	/* the least recently used */
		if (pk[i].used < p->used)
			p = &pk[i];
	pack_close(p);
	snprintf(path, sizeof(path), "/PICORADAR/MAPS/%s/Z%d.PFT", dir, z);
	p->f = plat_fopen(path);
	if (!p->f)
		return NULL;
	if (plat_fread_at(p->f, 0, h, 24) != 24 || memcmp(h, "PFT1", 4) || h[4] != z)
		goto bad;
	p->x0 = rd32(h + 8);
	p->y0 = rd32(h + 12);
	p->nx = rd32(h + 16);
	p->ny = rd32(h + 20);
	if (p->nx * p->ny > 65536)
		goto bad;
	p->off = malloc(p->nx * p->ny * 4);
	if (!p->off || plat_fread_at(p->f, 24, p->off, p->nx * p->ny * 4) != (int)(p->nx * p->ny * 4))
		goto bad;
	snprintf(p->dir, sizeof(p->dir), "%s", dir);
	p->z = z;
	p->used = ++pk_clock;
	return p;
bad:
	pack_close(p);
	return NULL;
}

/* ---- tiles known not to be in the cache, and failed downloads ---- */

#define KEY(z, x, y) (((uint64_t)(z) << 52) | ((uint64_t)(x) << 26) | (uint64_t)(y))
#define MISS_N 96
static uint64_t miss[MISS_N];
static int miss_at;
static struct { uint64_t key; uint32_t until; } bad[16];
static int bad_at;
static char miss_dir[16];
static uint64_t inflight;	/* key + 1 of the tile downloading now */

static int missing(uint64_t k)
{
	for (int i = 0; i < MISS_N; i++)
		if (miss[i] == k + 1)
			return 1;
	return 0;
}

static void miss_add(uint64_t k)
{
	miss[miss_at] = k + 1;
	miss_at = (miss_at + 1) % MISS_N;
}

static void miss_drop(uint64_t k)
{
	for (int i = 0; i < MISS_N; i++)
		if (miss[i] == k + 1)
			miss[i] = 0;
}

static int failed_recently(uint64_t k)
{
	for (int i = 0; i < 16; i++)
		if (bad[i].key == k + 1 && (int32_t)(bad[i].until - plat_ms()) > 0)
			return 1;
	return 0;
}

/* ---- finding a tile ---- */

typedef struct src {
	void *f;
	uint32_t off;
	int own;		/* a cache file: close it after */
	char path[80];
} src_t;

static void cache_path(const mapset_t *m, int z, long x, long y, char *out, int n)
{
	snprintf(out, n, "/PICORADAR/CACHE/%s/%d/%ld/%ld.565", m->dir, z, x, y);
}

static int find_src(const mapset_t *m, int z, long x, long y, src_t *s)
{
	uint64_t k = KEY(z, x, y);
	memset(s, 0, sizeof(*s));
	if (m->zooms & (1u << z)) {
		struct pack *p = pack_get(m->dir, z);
		if (p && x >= (long)p->x0 && y >= (long)p->y0 && x < (long)(p->x0 + p->nx) &&
		    y < (long)(p->y0 + p->ny)) {
			uint32_t off = p->off[(y - p->y0) * p->nx + (x - p->x0)];
			if (off) {
				s->f = p->f;
				s->off = off;
				return 1;
			}
		}
	}
	if (m->online < 0 || missing(k) || inflight == k + 1)	/* half written */
		return 0;
	cache_path(m, z, x, y, s->path, sizeof(s->path));
	s->f = plat_fopen(s->path);
	if (!s->f) {
		miss_add(k);
		return 0;
	}
	s->own = 1;
	return 1;
}

/* ---- drawing ---- */

static uint16_t row[256];

/* screen tile (tx, ty) at zoom z from source tile (sx, sy) at zoom z - k */
static int blit(src_t *s, int k, long tx, long ty, long sx, long sy, long ox, long oy)
{
	int x0 = (int)((tx << 8) - ox), y0 = (int)((ty << 8) - oy);
	int xa = x0 < 0 ? 0 : x0, xb = x0 + 256 > SCREEN_W ? SCREEN_W : x0 + 256;
	int ya = y0 < 0 ? 0 : y0, yb = y0 + 256 > SCREEN_H ? SCREEN_H : y0 + 256;
	long bx = (tx - (sx << k)) << 8, by = (ty - (sy << k)) << 8;	/* offset inside the source */
	long last = -1;
	for (int y = ya; y < yb; y++) {
		long r = (by + (y - y0)) >> k;
		uint16_t *d = &fb[y * SCREEN_W];
		if (r != last) {
			if (plat_fread_at(s->f, s->off + (uint32_t)r * 512, row, 512) != 512)
				return -1;
			last = r;
		}
		if (k == 0) {
			memcpy(d + xa, row + (xa - x0), (size_t)(xb - xa) * 2);
		} else {
			for (int x = xa; x < xb; x++)
				d[x] = row[(bx + (x - x0)) >> k];
		}
	}
	return 0;
}

/* the background where there is no tile: dark, with a faint grid */
static void plain(long ox, long oy)
{
	fb_clear(C_SEA);
	for (int x = 0; x < SCREEN_W; x++)
		if (((ox + x) & 127) == 0)
			fb_vline(x, 0, SCREEN_H, RGB(34, 50, 70));
	for (int y = 0; y < SCREEN_H; y++)
		if (((oy + y) & 127) == 0)
			fb_hline(0, y, SCREEN_W, RGB(34, 50, 70));
}

static const mapset_t *want_m;
static struct { int z; long x, y; int d; } want[16];
static int nwant;

int maps_draw(const mapset_t *m, int z, long cx, long cy)
{
	long ox = cx - SCREEN_W / 2, oy = cy - SCREEN_H / 2;
	nwant = 0;
	want_m = m;
	plain(ox, oy);
	if (!m)
		return 0;
	if (strcmp(miss_dir, m->dir)) {	/* another map: forget what was missing */
		memset(miss, 0, sizeof(miss));
		snprintf(miss_dir, sizeof(miss_dir), "%s", m->dir);
	}
	for (long ty = oy >> 8; ty <= (oy + SCREEN_H - 1) >> 8; ty++)
		for (long tx = ox >> 8; tx <= (ox + SCREEN_W - 1) >> 8; tx++) {
			int got = -1;
			if (tx < 0 || ty < 0 || tx >= (1L << z) || ty >= (1L << z))
				continue;
			for (int k = 0; k <= 5 && z - k >= 0; k++) {
				src_t s;
				int zs = z - k;
				if (zs > m->maxz)
					continue;
				if (!find_src(m, zs, tx >> k, ty >> k, &s))
					continue;
				int r = blit(&s, k, tx, ty, tx >> k, ty >> k, ox, oy);
				if (s.own) {
					plat_fclose(s.f);
					if (r) {	/* a broken cache file (power cut while writing?) */
						plat_remove(s.path);
						miss_add(KEY(zs, tx >> k, ty >> k));
					}
				}
				if (!r) {
					got = k;
					break;
				}
			}
			if (got != 0 && m->online >= 0 && z <= m->maxz && nwant < 16 &&
			    !failed_recently(KEY(z, tx, ty)) && inflight != KEY(z, tx, ty) + 1) {
				long ccx = (tx << 8) + 128 - cx, ccy = (ty << 8) + 128 - cy;
				want[nwant].z = z;
				want[nwant].x = tx;
				want[nwant].y = ty;
				want[nwant].d = (int)(ccx * ccx + ccy * ccy);
				nwant++;
			}
		}
	return nwant;
}

int maps_next_want(int *z, long *x, long *y, int *jpeg, char *url, int urlmax, char *path, int pathmax)
{
	int best = -1;
	const struct online *o;
	if (!want_m || want_m->online < 0)
		return 0;
	for (int i = 0; i < nwant; i++)
		if (want[i].z >= 0 && !failed_recently(KEY(want[i].z, want[i].x, want[i].y)) &&
		    (best < 0 || want[i].d < want[best].d))
			best = i;
	if (best < 0)
		return 0;
	o = &online[want_m->online];
	inflight = KEY(want[best].z, want[best].x, want[best].y) + 1;
	*z = want[best].z;
	*x = want[best].x;
	*y = want[best].y;
	want[best].z = -1;	/* taken */
	*jpeg = o->jpeg;
	if (o->yx)
		snprintf(url, urlmax, o->url, *z, *y, *x);
	else
		snprintf(url, urlmax, o->url, *z, *x, *y);
	cache_path(want_m, *z, *x, *y, path, pathmax);
	return 1;
}

static unsigned gen;
unsigned maps_generation(void) { return gen; }

int maps_wanting(void)
{
	int n = 0;
	if (!want_m || want_m->online < 0)
		return 0;
	for (int i = 0; i < nwant; i++)
		if (want[i].z >= 0 && !failed_recently(KEY(want[i].z, want[i].x, want[i].y)))
			n++;
	return n;
}

void maps_tile_done(int z, long x, long y, int ok)
{
	uint64_t k = KEY(z, x, y);
	inflight = 0;
	for (int i = 0; i < nwant; i++)	/* not again from an old list */
		if (want[i].z == z && want[i].x == x && want[i].y == y)
			want[i].z = -1;
	if (ok) {
		gen++;
		miss_drop(k);
	} else {	/* don't ask again for a minute */
		bad[bad_at].key = k + 1;
		bad[bad_at].until = plat_ms() + 60000;
		bad_at = (bad_at + 1) % 16;
	}
}
