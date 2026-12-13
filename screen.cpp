/*
 * Shared helpers for the full-screen pages of the NanoVNA V2 Plus4 firmware.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 */
#include "screen.hpp"
#include "Font.h"
#include "plot.hpp"

int scr_text_width(const char *s, int scale) {
  int w = 0;
  while (*s) w += FONT_GET_WIDTH((uint8_t)*s++) * scale;
  return w;
}

void scr_text(const char *s, int x, int y, uint16_t fg, uint16_t bg) {
  ili9341_set_foreground(fg);
  ili9341_set_background(bg);
  ili9341_drawstring(s, x, y);
}

// ili9341_drawstring_size() needs the whole character in the SPI buffer,
// which overflows above scale 3; this draws one font row at a time, so it
// never needs more than 8*scale*scale pixels.
int scr_text_scaled(const char *s, int x, int y, int scale, uint16_t fg, uint16_t bg) {
  while (*s) {
    uint8_t ch = *s++;
    const uint8_t *rows = FONT_GET_DATA(ch);
    int w = FONT_GET_WIDTH(ch);
    for (int r = 0; r < FONT_GET_HEIGHT; r++) {
      uint16_t *buf = ili9341_spi_buffer;
      for (int k = 0; k < scale; k++) {
        uint8_t bits = rows[r];
        for (int c = 0; c < w; c++, bits <<= 1) {
          uint16_t col = (bits & 0x80) ? fg : bg;
          for (int j = 0; j < scale; j++) *buf++ = col;
        }
      }
      ili9341_bulk(x, y + r * scale, w * scale, scale);
    }
    x += w * scale;
  }
  return x;
}

void scr_key(int i, const char *label, bool primary) {
  int x = i * SCR_KEY_W;
  if (!label || !label[0]) {
    ili9341_fill(x + 2, SCR_KEY_Y, SCR_KEY_W - 4, SCR_KEY_H - 2, SCR_BG);
    return;
  }
  uint16_t bg = primary ? SCR_ACCENT : SCR_KEY;
  uint16_t fg = primary ? SCR_BG : SCR_ACCENT;
  ili9341_fill(x + 2, SCR_KEY_Y, SCR_KEY_W - 4, SCR_KEY_H - 2, bg);
  scr_text(label, x + (SCR_KEY_W - scr_text_width(label, 1)) / 2,
           SCR_KEY_Y + (SCR_KEY_H - FONT_GET_HEIGHT) / 2, fg, bg);
}

int scr_key_at(int x, int y) {
  if (y < SCR_KEY_Y || x < 0 || x >= SCR_KEYS * SCR_KEY_W) return -1;
  return x / SCR_KEY_W;
}

void scr_bar(const char *title) {
  ili9341_fill(0, 0, LCD_WIDTH, SCR_BAR_H, SCR_BAR);
  scr_text(title, 8, 7, SCR_ACCENT, SCR_BAR);
}

void scr_list_row(int row, int num, const char *label, const char *value, bool selected) {
  int y = SCR_LIST_Y + row * SCR_ROW_H;
  uint16_t bg = selected ? SCR_BAR : SCR_BG;
  ili9341_fill(0, y, LCD_WIDTH, SCR_ROW_H - 1, bg);
  ili9341_fill(0, y + SCR_ROW_H - 1, LCD_WIDTH, 1, SCR_BAR);
  if (selected) ili9341_fill(0, y, 5, SCR_ROW_H - 1, SCR_ACCENT);
  char n[4];
  n[0] = '0' + (num / 10) % 10; n[1] = '0' + num % 10; n[2] = 0;
  int ty = y + (SCR_ROW_H - FONT_GET_HEIGHT) / 2;
  scr_text(n, 12, ty, SCR_DIM, bg);
  scr_text_scaled(label, 38, y + (SCR_ROW_H - 2 * FONT_GET_HEIGHT) / 2, 2,
                  selected ? SCR_ACCENT : SCR_TEXT, bg);
  if (value && value[0])
    scr_text(value, LCD_WIDTH - 12 - scr_text_width(value, 1), ty,
             selected ? SCR_ACCENT : SCR_DIM, bg);
}

void scr_list_blank(int row) {
  ili9341_fill(0, SCR_LIST_Y + row * SCR_ROW_H, LCD_WIDTH, SCR_ROW_H, SCR_BG);
}

int scr_list_row_at(int x, int y) {
  (void)x;
  if (y < SCR_LIST_Y || y >= SCR_LIST_Y + SCR_ROWS * SCR_ROW_H) return -1;
  return (y - SCR_LIST_Y) / SCR_ROW_H;
}
