/*
 * PicoRadar - PicoCalc LCD, RGB565 (see lcd.c)
 * Licence: 0BSD (see COPYING).
 */
#ifndef PF_LCD_H
#define PF_LCD_H
#include <stdint.h>
void lcd_init(void);
void lcd_present(const uint16_t *fb);	/* 320 x 320 RGB565; changed rows only */
void lcd_invalidate(void);
void lcd_display(int on);
#endif
