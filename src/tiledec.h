/*
 * PicoRadar - turning a downloaded map tile (PNG or JPEG, 256 x 256)
 * into the card's RGB565 cache file as it arrives
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_TILEDEC_H
#define PF_TILEDEC_H

#define TILE_MAX_BYTES (72 * 1024)	/* biggest JPEG tile held in RAM for decoding */
#define TILE_MAX_XRAM  (256 * 1024)	/* ... and in PSRAM, when there is some */
#define XRAM_JPEG      0x100000		/* where in PSRAM */

int tiledec_begin(const char *cache_path, int jpeg);	/* 0 ok */
void tiledec_feed(const char *data, int len);
/* ok: the download finished.  Returns 0 if the cache file is complete
 * (else it is removed). */
int tiledec_end(int ok);
const char *tiledec_error(void);

#endif
