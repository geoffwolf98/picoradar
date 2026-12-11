/*
 * PicoRadar - drawing on the 320 x 320 RGB565 frame buffer
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_FB_H
#define PF_FB_H

#include <stdint.h>
#include <stddef.h>
#include "plat.h"

#define RGB(r, g, b) ((uint16_t)((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | ((b) >> 3)))

#define C_BLACK  RGB(0, 0, 0)
#define C_WHITE  RGB(255, 255, 255)
#define C_YELLOW RGB(255, 220, 0)
#define C_RED    RGB(230, 30, 30)
#define C_GREY   RGB(150, 150, 150)
#define C_DGREY  RGB(70, 70, 70)
#define C_BAR    RGB(16, 24, 40)
#define C_CYAN   RGB(0, 220, 255)
#define C_GREEN  RGB(40, 220, 90)
#define C_ORANGE RGB(255, 150, 0)
#define C_SEA    RGB(22, 34, 50)

extern uint16_t fb[SCREEN_W * SCREEN_H];

void fb_clear(uint16_t c);
void fb_pixel(int x, int y, uint16_t c);
void fb_fill(int x, int y, int w, int h, uint16_t c);
/* darken a rectangle to about a quarter (panels over the map) */
void fb_shade(int x, int y, int w, int h);
void fb_hline(int x, int y, int w, uint16_t c);
void fb_vline(int x, int y, int h, uint16_t c);
void fb_rect(int x, int y, int w, int h, uint16_t c);
void fb_line(int x0, int y0, int x1, int y1, uint16_t c);
void fb_circle(int cx, int cy, int r, uint16_t c, int dotted);
void fb_disc(int cx, int cy, int r, uint16_t c);
void fb_tri(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c);

/* text in the built-in fonts (FONT_* from fonts_gen.h); y is the
 * baseline; returns the x after the text */
int fb_text(int x, int y, int font, const char *s, uint16_t c);
int fb_textn(int x, int y, int font, const char *s, int n, uint16_t c);
/* with a 1 pixel dark outline, for labels on the map */
int fb_text_halo(int x, int y, int font, const char *s, uint16_t c, uint16_t halo);
int fb_text_w(int font, const char *s);
/* text cut with "..." to fit w pixels */
int fb_text_fit(int x, int y, int font, const char *s, int w, uint16_t c);

/* a colour on a blue-green-yellow-red scale for altitude (tar1090 like) */
uint16_t fb_alt_colour(int32_t alt_ft);

#endif
