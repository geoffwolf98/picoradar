/*
 * PicoRadar - the map tile cache: count, clear, trim
 * Licence: 0BSD (see COPYING).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "cache.h"
#include "plat.h"
#include "geo.h"

#define BINS 64

/* what a walk does with each tile file */
enum { W_COUNT, W_CLEAR, W_HIST, W_TRIM };

static struct {
	int mode, done;
	double hl, ho;			/* home */
	int hist[BINS];
	int cut_bin, cut_left;		/* trim: all above cut_bin, and cut_left from it */
	int removed;
	cache_progress_fn progress;
} w;

/* distance (nm) from home to the nearest point of tile z/x/y */
static double tile_dist(int z, long x, long y)
{
	double n = (double)(1L << z), lon0 = x / n * 360 - 180, lon1 = (x + 1) / n * 360 - 180;
	double latn = atan(sinh(3.14159265358979 * (1 - 2 * y / n))) * 57.29577951;
	double lats = atan(sinh(3.14159265358979 * (1 - 2 * (y + 1) / n))) * 57.29577951;
	double la = w.hl < lats ? lats : w.hl > latn ? latn : w.hl;
	double lo = w.ho < lon0 ? lon0 : w.ho > lon1 ? lon1 : w.ho;
	return geo_dist_nm(w.hl, w.ho, la, lo);
}

static int bin_of(double nm)
{
	int b = (int)(log2(1 + nm) * 6);	/* finer near home */
	return b < 0 ? 0 : b >= BINS ? BINS - 1 : b;
}

static void tick(void)
{
	w.done++;
	if (w.progress && w.done % 100 == 0)
		w.progress(w.done);
}

static void file(const char *path, int z, long x, long y)
{
	int b;
	switch (w.mode) {
	case W_COUNT:
		break;
	case W_CLEAR:
		if (!plat_remove(path))
			w.removed++;
		break;
	case W_HIST:
		w.hist[bin_of(tile_dist(z, x, y))]++;
		break;
	case W_TRIM:
		b = bin_of(tile_dist(z, x, y));
		if (b > w.cut_bin || (b == w.cut_bin && w.cut_left > 0)) {
			if (b == w.cut_bin)
				w.cut_left--;
			if (!plat_remove(path))
				w.removed++;
		}
		break;
	}
	tick();
}

/* path at depth: 0 the cache, 1 a map, 2 a zoom, 3 an x, and files in 3 */
static void walk(const char *path, int depth, int z, long x)
{
	char name[32], sub[128];
	int is_dir;
	void *d = plat_opendir(path);
	if (!d)
		return;
	while (plat_readdir(d, name, &is_dir)) {
		snprintf(sub, sizeof(sub), "%s/%s", path, name);
		if (is_dir && depth < 3) {
			walk(sub, depth + 1, depth == 1 ? atoi(name) : z, depth == 2 ? atol(name) : x);
			if (w.mode == W_CLEAR || w.mode == W_TRIM)
				plat_remove(sub);	/* only goes if it is empty now */
		} else if (!is_dir && depth == 3) {
			file(sub, z, x, atol(name));
		} else if (!is_dir && w.mode == W_CLEAR) {
			plat_remove(sub);	/* anything else left in there */
		}
	}
	plat_closedir(d);
}

static void start(int mode, cache_progress_fn progress)
{
	memset(&w, 0, sizeof(w));
	w.mode = mode;
	w.progress = progress;
}

int cache_count(cache_progress_fn progress)
{
	start(W_COUNT, progress);
	walk(CACHE_ROOT, 0, 0, 0);
	return w.done;
}

int cache_clear(cache_progress_fn progress)
{
	start(W_CLEAR, progress);
	walk(CACHE_ROOT, 0, 0, 0);
	return w.removed;
}

int cache_trim(double hl, double ho, int keep, cache_progress_fn progress)
{
	int total, over, sum = 0;
	start(W_HIST, progress);
	w.hl = hl;
	w.ho = ho;
	walk(CACHE_ROOT, 0, 0, 0);
	total = w.done;
	over = total - keep;
	if (over <= 0)
		return total;
	/* from the farthest bin in: where the cut falls */
	w.cut_bin = BINS - 1;
	for (int b = BINS - 1; b >= 0; b--) {
		if (sum + w.hist[b] >= over) {
			w.cut_bin = b;
			w.cut_left = over - sum;
			break;
		}
		sum += w.hist[b];
	}
	{
		int cb = w.cut_bin, cl = w.cut_left;
		cache_progress_fn pg = w.progress;
		start(W_TRIM, pg);
		w.hl = hl;
		w.ho = ho;
		w.cut_bin = cb;
		w.cut_left = cl;
	}
	walk(CACHE_ROOT, 0, 0, 0);
	return total - w.removed;
}
