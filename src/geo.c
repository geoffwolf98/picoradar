/*
 * PicoRadar - map projection and distances
 * Licence: 0BSD (see COPYING).
 */
#include <math.h>
#include "geo.h"

#define PI 3.14159265358979323846
#define RAD (PI / 180.0)

void geo_to_px(double lat, double lon, int z, double *x, double *y)
{
	double n = TILE_PX * (double)(1u << z), s;
	if (lat > 85.05)
		lat = 85.05;
	if (lat < -85.05)
		lat = -85.05;
	s = sin(lat * RAD);
	*x = (lon + 180.0) / 360.0 * n;
	*y = (0.5 - log((1 + s) / (1 - s)) / (4 * PI)) * n;
}

void geo_from_px(double x, double y, int z, double *lat, double *lon)
{
	double n = TILE_PX * (double)(1u << z);
	*lon = x / n * 360.0 - 180.0;
	*lat = atan(sinh(PI * (1 - 2 * y / n))) / RAD;
}

double geo_dist_nm(double lat1, double lon1, double lat2, double lon2)
{
	double dlat = (lat2 - lat1) * RAD, dlon = (lon2 - lon1) * RAD;
	double a = sin(dlat / 2) * sin(dlat / 2) +
		   cos(lat1 * RAD) * cos(lat2 * RAD) * sin(dlon / 2) * sin(dlon / 2);
	return 2 * atan2(sqrt(a), sqrt(1 - a)) * 3440.065;	/* Earth radius in nm */
}

double geo_bearing(double lat1, double lon1, double lat2, double lon2)
{
	double y = sin((lon2 - lon1) * RAD) * cos(lat2 * RAD);
	double x = cos(lat1 * RAD) * sin(lat2 * RAD) -
		   sin(lat1 * RAD) * cos(lat2 * RAD) * cos((lon2 - lon1) * RAD);
	double b = atan2(y, x) / RAD;
	return b < 0 ? b + 360 : b;
}

const char *geo_compass(double brg)
{
	static const char *const p[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
	return p[(int)((brg + 22.5) / 45.0) & 7];
}
