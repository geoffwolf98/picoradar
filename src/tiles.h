/*
 * PicoRadar - the map: tiles from the internet (cached on the card as
 * they arrive) and from pack files made on a PC by tools/pfmaps.py.
 *
 * A map is either an online source (satellite, topo, OSM, CARTO), which
 * also uses a pack set of the same name if there is one, or a pack set on
 * its own.  For each tile the map looks in the pack, then the card cache;
 * if neither has it, the nearest lower zoom level's tile is shown
 * enlarged and the tile is asked for.
 *
 * Pack files: /PICORADAR/MAPS/<SET>/INFO.TXT and Z<zoom>.PFT:
 *   "PFT1", u8 zoom, 3 bytes 0, u32 x0, u32 y0, u32 nx, u32 ny  (24 bytes)
 *   u32 offset[nx * ny]  (row by row from y0; 0: no tile)
 *   tiles: 256 x 256 RGB565 pixels, little-endian, row by row
 * Cache: /PICORADAR/CACHE/<SET>/<z>/<x>/<y>.565, one tile as above.
 *
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_TILES_H
#define PF_TILES_H

#define MAPS_MAX 12
#define ZOOM_MIN 3
#define ZOOM_MAX 17

typedef struct mapset {
	char dir[16];		/* pack / cache folder name */
	char name[32];
	char attrib[64];
	unsigned zooms;		/* bit z: Z<z>.PFT present */
	int online;		/* index of the online source, -1: packs only */
	int maxz;
} mapset_t;

int maps_scan(mapset_t *out, int max);
/* draw with the screen centre at world pixel (cx, cy) of zoom z; m NULL:
 * plain background.  Returns how many tiles (of those on screen) are
 * missing and wanted from the internet. */
int maps_draw(const mapset_t *m, int z, long cx, long cy);
void maps_close(void);

/* the next tile to download for the last map drawn (nearest the centre
 * first): 1 and its URL and cache path, or 0 */
int maps_next_want(int *z, long *x, long *y, int *jpeg, char *url, int urlmax, char *path, int pathmax);
/* changes whenever a tile arrives (the drawn map is out of date) */
unsigned maps_generation(void);
/* tiles still wanted (not being fetched, not failed lately) */
int maps_wanting(void);
/* the download of tile z/x/y finished (ok: it is in the cache now) */
void maps_tile_done(int z, long x, long y, int ok);

#endif
