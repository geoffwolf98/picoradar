/*
 * PicoRadar - looking after the map tile cache on the card
 * (/PICORADAR/CACHE/<map>/<z>/<x>/<y>.565, 128 KB each): counting it,
 * clearing it, and trimming it to a size by removing the tiles farthest
 * from home first.
 * Licence: 0BSD (see COPYING).
 */
#ifndef PR_CACHE_H
#define PR_CACHE_H

#define CACHE_ROOT "/PICORADAR/CACHE"
#define CACHE_TILE_KB 128

/* progress: called now and then with the files done so far */
typedef void (*cache_progress_fn)(int done);

int cache_count(cache_progress_fn progress);
/* delete it all; returns tiles deleted */
int cache_clear(cache_progress_fn progress);
/* remove the tiles farthest from home until keep are left; returns the
 * tiles left */
int cache_trim(double home_lat, double home_lon, int keep, cache_progress_fn progress);

#endif
