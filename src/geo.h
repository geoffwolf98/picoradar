/*
 * PicoRadar - Web Mercator (the slippy map tiles' projection) and
 * great circle distance and bearing
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_GEO_H
#define PF_GEO_H

#define TILE_PX 256

/* world pixel coordinates at zoom z (0 .. 256 * 2^z) */
void geo_to_px(double lat, double lon, int z, double *x, double *y);
void geo_from_px(double x, double y, int z, double *lat, double *lon);
double geo_dist_nm(double lat1, double lon1, double lat2, double lon2);
double geo_bearing(double lat1, double lon1, double lat2, double lon2);
/* "N" "NE" ... for a bearing */
const char *geo_compass(double brg);

#endif
