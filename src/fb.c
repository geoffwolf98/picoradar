/*
 * PicoRadar - RGB565 drawing
 * Licence: 0BSD (see COPYING).
 */
#include <string.h>
#include <stdlib.h>
#include "fb.h"
#include "font.h"
#include "utf8.h"

uint16_t fb[SCREEN_W * SCREEN_H];

void fb_clear(uint16_t c)
{
	for (int i = 0; i < SCREEN_W * SCREEN_H; i++)
		fb[i] = c;
}

void fb_pixel(int x, int y, uint16_t c)
{
	if ((unsigned)x < SCREEN_W && (unsigned)y < SCREEN_H)
		fb[y * SCREEN_W + x] = c;
}

static int clip(int *x, int *y, int *w, int *h)
{
	if (*x < 0) { *w += *x; *x = 0; }
	if (*y < 0) { *h += *y; *y = 0; }
	if (*x + *w > SCREEN_W) *w = SCREEN_W - *x;
	if (*y + *h > SCREEN_H) *h = SCREEN_H - *y;
	return *w > 0 && *h > 0;
}

void fb_fill(int x, int y, int w, int h, uint16_t c)
{
	if (!clip(&x, &y, &w, &h))
		return;
	for (int j = 0; j < h; j++) {
		uint16_t *p = &fb[(y + j) * SCREEN_W + x];
		for (int i = 0; i < w; i++)
			p[i] = c;
	}
}

void fb_shade(int x, int y, int w, int h)
{
	if (!clip(&x, &y, &w, &h))
		return;
	for (int j = 0; j < h; j++) {
		uint16_t *p = &fb[(y + j) * SCREEN_W + x];
		for (int i = 0; i < w; i++)	/* each of R, G, B to a quarter */
			p[i] = (uint16_t)((p[i] >> 2) & 0x39e7);
	}
}

void fb_hline(int x, int y, int w, uint16_t c) { fb_fill(x, y, w, 1, c); }
void fb_vline(int x, int y, int h, uint16_t c) { fb_fill(x, y, 1, h, c); }

void fb_rect(int x, int y, int w, int h, uint16_t c)
{
	fb_hline(x, y, w, c);
	fb_hline(x, y + h - 1, w, c);
	fb_vline(x, y, h, c);
	fb_vline(x + w - 1, y, h, c);
}

void fb_line(int x0, int y0, int x1, int y1, uint16_t c)
{
	int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
	int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
	int err = dx + dy, n = 0;
	/* far off screen: nothing to draw (and no long loop) */
	if ((x0 < -2000 && x1 < -2000) || (x0 > 2000 && x1 > 2000) ||
	    (y0 < -2000 && y1 < -2000) || (y0 > 2000 && y1 > 2000))
		return;
	for (;;) {
		fb_pixel(x0, y0, c);
		if ((x0 == x1 && y0 == y1) || ++n > 4000)
			break;
		int e2 = 2 * err;
		if (e2 >= dy) { err += dy; x0 += sx; }
		if (e2 <= dx) { err += dx; y0 += sy; }
	}
}

void fb_circle(int cx, int cy, int r, uint16_t c, int dotted)
{
	int x = r, y = 0, err = 1 - r, n = 0;
	while (x >= y) {
		if (!dotted || (n & 2)) {
			fb_pixel(cx + x, cy + y, c); fb_pixel(cx - x, cy + y, c);
			fb_pixel(cx + x, cy - y, c); fb_pixel(cx - x, cy - y, c);
			fb_pixel(cx + y, cy + x, c); fb_pixel(cx - y, cy + x, c);
			fb_pixel(cx + y, cy - x, c); fb_pixel(cx - y, cy - x, c);
		}
		n++;
		y++;
		if (err < 0) {
			err += 2 * y + 1;
		} else {
			x--;
			err += 2 * (y - x) + 1;
		}
	}
}

void fb_disc(int cx, int cy, int r, uint16_t c)
{
	for (int y = -r; y <= r; y++) {
		int w = 0;
		while ((w + 1) * (w + 1) + y * y <= r * r + r)
			w++;
		fb_hline(cx - w, cy + y, 2 * w + 1, c);
	}
}

void fb_tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c)
{
	int t;
#define SWAP(a, b) (t = a, a = b, b = t)
	if (y0 > y1) { SWAP(y0, y1); SWAP(x0, x1); }
	if (y1 > y2) { SWAP(y1, y2); SWAP(x1, x2); }
	if (y0 > y1) { SWAP(y0, y1); SWAP(x0, x1); }
#undef SWAP
	if (y2 == y0) {
		int a = x0, b = x0;
		if (x1 < a) a = x1;
		if (x1 > b) b = x1;
		if (x2 < a) a = x2;
		if (x2 > b) b = x2;
		fb_hline(a, y0, b - a + 1, c);
		return;
	}
	for (int y = y0; y <= y2; y++) {
		int xa = x0 + (x2 - x0) * (y - y0) / (y2 - y0), xb;
		if (y < y1)
			xb = x0 + (x1 - x0) * (y - y0) / (y1 - y0);
		else if (y2 != y1)
			xb = x1 + (x2 - x1) * (y - y1) / (y2 - y1);
		else
			xb = x1;
		if (xa > xb) { t = xa; xa = xb; xb = t; }
		fb_hline(xa, y, xb - xa + 1, c);
	}
}

/* ---- text ---- */

static uint16_t blend(uint16_t a, uint16_t b, int k)	/* k/3 of b over a */
{
	int r = ((a >> 11) * (3 - k) + (b >> 11) * k) / 3;
	int g = (((a >> 5) & 63) * (3 - k) + ((b >> 5) & 63) * k) / 3;
	int bl = ((a & 31) * (3 - k) + (b & 31) * k) / 3;
	return (uint16_t)((r << 11) | (g << 5) | bl);
}

static void glyph_draw(const glyph_t *g, int x, int y, uint16_t c)
{
	int gx = x + g->xoff, gy = y - g->top;
	if (g->bpp == 2) {
		int rb = (g->w + 3) / 4;
		for (int j = 0; j < g->h; j++)
			for (int i = 0; i < g->w; i++) {
				int v = (g->bits[j * rb + i / 4] >> (6 - 2 * (i & 3))) & 3;
				int px = gx + i, py = gy + j;
				if (v && (unsigned)px < SCREEN_W && (unsigned)py < SCREEN_H) {
					uint16_t *p = &fb[py * SCREEN_W + px];
					*p = v == 3 ? c : blend(*p, c, v);
				}
			}
	} else {
		int rb = (g->w + 7) / 8;
		for (int j = 0; j < g->h; j++)
			for (int i = 0; i < g->w; i++)
				if (g->bits[j * rb + i / 8] & (0x80 >> (i & 7)))
					fb_pixel(gx + i, gy + j, c);
	}
}

int fb_textn(int x, int y, int font, const char *s, int n, uint16_t c)
{
	const uint8_t *p = (const uint8_t *)s, *e = p + n;
	while (p < e && *p) {
		uint32_t cp = *p < 0x80 ? *p++ : utf8_next(&p, e);
		glyph_t g;
		font_glyph(font, cp, &g);
		glyph_draw(&g, x, y, c);
		x += g.adv;
	}
	return x;
}

int fb_text(int x, int y, int font, const char *s, uint16_t c)
{
	return fb_textn(x, y, font, s, (int)strlen(s), c);
}

int fb_text_halo(int x, int y, int font, const char *s, uint16_t c, uint16_t halo)
{
	static const int8_t d[8][2] = { {-1,0},{1,0},{0,-1},{0,1},{-1,-1},{1,1},{-1,1},{1,-1} };
	for (int i = 0; i < 8; i++)
		fb_text(x + d[i][0], y + d[i][1], font, s, halo);
	return fb_text(x, y, font, s, c);
}

int fb_text_w(int font, const char *s)
{
	return font_width(font, s, strlen(s));
}

int fb_text_fit(int x, int y, int font, const char *s, int w, uint16_t c)
{
	int n = (int)strlen(s);
	if (font_width(font, s, (size_t)n) <= w)
		return fb_text(x, y, font, s, c);
	int dots = font_width(font, "...", 3);
	while (n > 0 && font_width(font, s, (size_t)n) + dots > w)
		n--;
	while (n > 0 && (s[n] & 0xc0) == 0x80)	/* not inside a UTF-8 sequence */
		n--;
	x = fb_textn(x, y, font, s, n, c);
	return fb_text(x, y, font, "...", c);
}

uint16_t fb_alt_colour(int32_t alt)
{
	/* ground grey; then orange (low) through yellow, green, cyan, blue,
	 * to magenta at 40000 ft and above */
	static const uint8_t stops[][4] = {	/* thousands of ft, r, g, b */
		{ 0, 255, 120, 0 }, { 4, 255, 220, 0 }, { 10, 90, 230, 60 },
		{ 20, 0, 210, 230 }, { 30, 60, 110, 255 }, { 40, 230, 60, 230 },
	};
	if (alt == -100000)
		return RGB(160, 160, 160);
	if (alt < 0)
		alt = 0;
	for (int i = 1; i < (int)(sizeof(stops) / sizeof(stops[0])); i++) {
		int a0 = stops[i - 1][0] * 1000, a1 = stops[i][0] * 1000;
		if (alt <= a1) {
			int k = (alt - a0) * 256 / (a1 - a0);
			int r = stops[i - 1][1] + (stops[i][1] - stops[i - 1][1]) * k / 256;
			int g = stops[i - 1][2] + (stops[i][2] - stops[i - 1][2]) * k / 256;
			int b = stops[i - 1][3] + (stops[i][3] - stops[i - 1][3]) * k / 256;
			return RGB(r, g, b);
		}
	}
	return RGB(230, 60, 230);
}
