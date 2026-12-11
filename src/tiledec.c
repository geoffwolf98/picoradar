/*
 * PicoRadar - map tile decoding: PNG through pngle (streamed as it
 * downloads, about 45 KB of RAM while it runs), JPEG through ChaN's
 * TJpgDec (the tile is held, then decoded a band of rows at a time).
 * Rows go straight to the cache file, so no 128 KB tile is ever in RAM.
 * Licence: 0BSD (see COPYING).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tiledec.h"
#include "plat.h"
#include "fb.h"
#include "pngle.h"
#include "tjpgd.h"

static struct {
	int active, jpeg, failed;
	char path[96];
	void *out;
	int next_row;		/* rows written so far */
	uint16_t row[256];
	pngle_t *png;
	uint8_t *buf;		/* JPEG bytes (NULL: in PSRAM) */
	int n, pos, max;
	char err[40];
} d;

static void failed(const char *why)
{
	if (!d.failed)
		snprintf(d.err, sizeof(d.err), "%s", why);
	d.failed = 1;
}

static void put_row(const uint16_t *row)
{
	if (d.failed)
		return;
	if (plat_wwrite(d.out, row, 512))
		failed("card write failed");
	d.next_row++;
}

/* ---- PNG ---- */

static void png_init(pngle_t *p, uint32_t w, uint32_t h)
{
	pngle_ihdr_t *ih = pngle_get_ihdr(p);
	if (w != 256 || h != 256)
		failed("tile not 256 x 256");
	else if (ih && ih->interlace)
		failed("interlaced tile");
}

static void png_draw(pngle_t *p, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t c[4])
{
	unsigned r = c[0], g = c[1], b = c[2], a = c[3];
	(void)p; (void)w; (void)h;
	if (d.failed || x > 255 || (int)y != d.next_row)
		return;
	if (a < 255) {	/* see-through: over the plain map background */
		r = (r * a + 22 * (255 - a)) / 255;
		g = (g * a + 34 * (255 - a)) / 255;
		b = (b * a + 50 * (255 - a)) / 255;
	}
	d.row[x] = RGB(r, g, b);
	if (x == 255)
		put_row(d.row);
}

/* ---- JPEG ---- */

static uint16_t *band;		/* 256 x 16 rows, one MCU row */
static int band_top, band_h;

static size_t jpg_in(JDEC *jd, uint8_t *buf, size_t n)
{
	(void)jd;
	if ((int)n > d.n - d.pos)
		n = (size_t)(d.n - d.pos);
	if (buf) {
		if (d.buf)
			memcpy(buf, d.buf + d.pos, n);
		else
			plat_xram_read(XRAM_JPEG + (uint32_t)d.pos, buf, (uint32_t)n);
	}
	d.pos += (int)n;
	return n;
}

static int jpg_out(JDEC *jd, void *bitmap, JRECT *r)
{
	const uint16_t *s = bitmap;
	int w = r->right - r->left + 1;
	(void)jd;
	if (r->top != band_top) {	/* a new MCU row: the last one is complete */
		for (int y = 0; y < band_h && band_top + y < 256; y++)
			put_row(band + y * 256);
		band_top = r->top;
	}
	for (int y = r->top; y <= r->bottom && y - band_top < band_h; y++)
		memcpy(band + (y - band_top) * 256 + r->left, s + (y - r->top) * w, (size_t)w * 2);
	return !d.failed;
}

static void jpg_decode(void)
{
	JDEC jd;
	void *work = malloc(TJPGD_WORKSPACE_SIZE);
	if (!work) {
		failed("no memory for JPEG");
		return;
	}
	d.pos = 0;
	if (jd_prepare(&jd, jpg_in, work, TJPGD_WORKSPACE_SIZE, NULL) != JDR_OK) {
		failed("bad JPEG");
	} else if (jd.width != 256 || jd.height != 256) {
		failed("tile not 256 x 256");
	} else {
		jd.swap = 0;	/* this TJpgDec copy can byte-swap RGB565; we want it as is */
		band_h = jd.msy * 8;
		band_top = 0;
		band = malloc(256 * 16 * 2);
		if (!band) {
			failed("no memory for JPEG");
		} else {
			if (jd_decomp(&jd, jpg_out, 0) != JDR_OK)
				failed("bad JPEG");
			for (int y = 0; y < band_h && band_top + y < 256; y++)
				put_row(band + y * 256);
			free(band);
			band = NULL;
		}
	}
	free(work);
}

/* ---- the session ---- */

int tiledec_begin(const char *path, int jpeg)
{
	if (d.active)
		tiledec_end(0);
	memset(&d, 0, sizeof(d));
	snprintf(d.path, sizeof(d.path), "%s", path);
	d.jpeg = jpeg;
	if (jpeg && plat_xram_size() >= XRAM_JPEG + TILE_MAX_XRAM) {
		d.max = TILE_MAX_XRAM;	/* bytes to PSRAM as they arrive */
	} else if (jpeg) {
		d.max = TILE_MAX_BYTES;
		d.buf = malloc(TILE_MAX_BYTES);
		if (!d.buf) {
			snprintf(d.err, sizeof(d.err), "no memory for the tile");
			return -1;
		}
	} else {
		d.png = pngle_new();
		if (!d.png) {
			snprintf(d.err, sizeof(d.err), "no memory for PNG");
			return -1;
		}
		pngle_set_init_callback(d.png, png_init);
		pngle_set_draw_callback(d.png, png_draw);
	}
	d.out = plat_wopen(path);
	if (!d.out) {
		snprintf(d.err, sizeof(d.err), "can't write the card");
		free(d.buf);
		d.buf = NULL;
		if (d.png)
			pngle_destroy(d.png);
		d.png = NULL;
		return -1;
	}
	d.active = 1;
	return 0;
}

void tiledec_feed(const char *data, int len)
{
	if (!d.active || d.failed)
		return;
	if (d.jpeg) {
		if (d.n + len > d.max) {
			failed("tile too big");
			return;
		}
		if (d.buf)
			memcpy(d.buf + d.n, data, (size_t)len);
		else
			plat_xram_write(XRAM_JPEG + (uint32_t)d.n, data, (uint32_t)len);
		d.n += len;
		return;
	}
	while (len > 0 && !d.failed) {
		int k = pngle_feed(d.png, data, (size_t)len);
		if (k < 0) {
			failed(pngle_error(d.png));
			return;
		}
		if (k == 0)
			break;
		data += k;
		len -= k;
	}
}

int tiledec_end(int ok)
{
	int good;
	if (!d.active)
		return -1;
	if (!ok)
		failed("download failed");
	if (d.jpeg && !d.failed)
		jpg_decode();
	good = !d.failed && d.next_row == 256;
	if (!d.failed && !good)
		failed("tile cut short");
	if (plat_wclose(d.out) && good) {
		good = 0;
		failed("card write failed");
	}
	if (!good)
		plat_remove(d.path);
	if (d.png)
		pngle_destroy(d.png);
	free(d.buf);
	d.png = NULL;
	d.buf = NULL;
	d.active = 0;
	return good ? 0 : -1;
}

const char *tiledec_error(void)
{
	return d.err;
}
