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

// ---- themes --------------------------------------------------------------
// The day theme is not the dark one inverted: yellow cannot be read on
// white, so values and the main key are dark blue, and green and orange are
// darker. The night theme keeps everything red, the status colours apart by
// brightness.
static const scr_theme_t scr_themes[THEME_COUNT] = {
  { // dark
    RGB565(  0,   0,   0), RGB565( 28,  28,  28), RGB565( 45,  45,  45), RGB565(235, 235, 235),
    RGB565(150, 150, 150), RGB565(255, 200,   0), RGB565( 60, 220, 120), RGB565(255, 140,   0),
    RGB565(255,  60,  60), RGB565( 70,  70,  70),
    RGB565( 28,  28,  28), RGB565( 45,  45,  45),
    RGB565( 24,  20,   0), RGB565( 60, 170, 110), RGB565(255, 220,   0), RGB565( 80, 200, 255),
    RGB565(110, 110, 110) },
  { // day: picked on the Plus4 panel, whose mid and near-white tones change
    // a lot with the viewing angle: only white, very dark tones and pure
    // colours keep their look. So the top bar, the keys and the band in the
    // charts stay white, and keys get an outline instead.
    RGB565(255, 255, 255), RGB565(255, 255, 255), RGB565(255, 255, 255), RGB565(  0,   0,   0),
    RGB565( 30,  30,  30), RGB565( 10,  10,  60), RGB565(  0,  30,   0), RGB565(100,   0,   0),
    RGB565(255,   0,   0), RGB565(190, 190, 190),
    RGB565( 30,  30,  30), RGB565(190, 190, 190),
    RGB565(255, 255, 255), RGB565(  0,  30,   0), RGB565( 10,  10,  60), RGB565(100,   0,   0),
    RGB565( 30,  30,  30) },
  { // night: pure reds only (green and blue at zero), since on the Plus4
    // panel any green or blue in a mid tone turns the red pink; black keys
    // and bar with an outline, as in the day theme
    RGB565(  0,   0,   0), RGB565(  0,   0,   0), RGB565(  0,   0,   0), RGB565(210,   0,   0),
    RGB565(160,   0,   0), RGB565(255,   0,   0), RGB565(255,   0,   0), RGB565(255,   0,   0),
    RGB565(255,   0,   0), RGB565( 70,   0,   0),
    RGB565(100,   0,   0), RGB565( 50,   0,   0),
    RGB565(  0,   0,   0), RGB565(150,   0,   0), RGB565(255,   0,   0), RGB565(140,   0,   0),
    RGB565(160,   0,   0) },
};
const scr_theme_t *scr_th = &scr_themes[THEME_DARK];
void scr_set_theme(int t) { scr_th = &scr_themes[(unsigned)t < THEME_COUNT ? t : THEME_DARK]; }
int  scr_theme(void) { return (int)(scr_th - scr_themes); }

void scr_keybox(int x, int y, int w, int h, uint16_t bg) {
  ili9341_fill(x, y, w, h, bg);
  if (bg != SCR_BG) return;
  ili9341_fill(x, y, w, 1, SCR_EDGE);
  ili9341_fill(x, y + h - 1, w, 1, SCR_EDGE);
  ili9341_fill(x, y, 1, h, SCR_EDGE);
  ili9341_fill(x + w - 1, y, 1, h, SCR_EDGE);
}
#include "lang.hpp"
#include "calwiz.hpp"
#include "Font.h"
#include "plot.hpp"
#include <mculib/printf.hpp>
#include <string.h>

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

int scr_text_wrap(const char *s, int x, int y, int w, uint16_t fg, uint16_t bg) {
  char line[96];
  while (*s) {
    // the longest run of whole words that fits; a single long word is cut
    int n = 0, cut = 0, width = 0;
    while (s[n] && n < (int)sizeof(line) - 1) {
      width += FONT_GET_WIDTH((uint8_t)s[n]);
      if (width > w) break;
      n++;
      if (s[n] == ' ' || s[n] == 0) cut = n;
    }
    if (!s[n]) cut = n;
    if (cut == 0) cut = n ? n : 1;
    memcpy(line, s, cut);
    line[cut] = 0;
    scr_text(line, x, y, fg, bg);
    y += SCR_LINE_H;
    s += cut;
    while (*s == ' ') s++;
  }
  return y;
}

int scr_para(const char *const *lines, int n, int x, int y, int w, uint16_t fg, uint16_t bg) {
  char buf[320];
  int len = 0;
  for (int i = 0; i <= n; i++) {
    if (i == n || !lines[i][0]) {
      buf[len] = 0;
      if (len) y = scr_text_wrap(buf, x, y, w, fg, bg);
      if (i < n) y += SCR_LINE_H / 2;
      len = 0;
      continue;
    }
    if (len && len < (int)sizeof(buf) - 1) buf[len++] = ' ';
    for (const char *s = lines[i]; *s && len < (int)sizeof(buf) - 1; ) buf[len++] = *s++;
  }
  return y;
}

void scr_key(int i, const char *label, bool primary) {
  int x = i * SCR_KEY_W;
  if (!label || !label[0]) {
    ili9341_fill(x + 2, SCR_KEY_Y, SCR_KEY_W - 4, SCR_KEY_H - 2, SCR_BG);
    return;
  }
  uint16_t bg = primary ? SCR_ACCENT : SCR_KEY;
  uint16_t fg = primary ? SCR_BG : SCR_ACCENT;
  scr_keybox(x + 2, SCR_KEY_Y, SCR_KEY_W - 4, SCR_KEY_H - 2, bg);
  scr_text(label, x + (SCR_KEY_W - scr_text_width(label, 1)) / 2,
           SCR_KEY_Y + (SCR_KEY_H - FONT_GET_HEIGHT) / 2, fg, bg);
}

int scr_key_at(int x, int y) {
  if (y < SCR_KEY_Y || x < 0 || x >= SCR_KEYS * SCR_KEY_W) return -1;
  return x / SCR_KEY_W;
}

void scr_bar(const char *title) {
  ili9341_fill(0, 0, LCD_WIDTH, SCR_BAR_H, SCR_BAR);
  if (SCR_BAR == SCR_BG) ili9341_fill(0, SCR_BAR_H - 1, LCD_WIDTH, 1, SCR_EDGE);
  scr_text(title, 8, SCR_BAR_TY, SCR_ACCENT, SCR_BAR);
}

void scr_list_row(int row, int num, const char *label, const char *value, bool selected) {
  int y = SCR_LIST_Y + row * SCR_ROW_H;
  uint16_t bg = selected ? SCR_BAR : SCR_BG;
  ili9341_fill(0, y, LCD_WIDTH, SCR_ROW_H - 1, bg);
  ili9341_fill(0, y + SCR_ROW_H - 1, LCD_WIDTH, 1, SCR_EDGE);
  if (selected) ili9341_fill(0, y, 5, SCR_ROW_H - 1, SCR_ACCENT);
  char n[4];
  n[0] = '0' + (num / 10) % 10; n[1] = '0' + num % 10; n[2] = 0;
  int ty = y + (SCR_ROW_H - FONT_GET_HEIGHT) / 2;
  scr_text(n, 12, ty, SCR_DIM, bg);
  scr_text_scaled(label, SCR_SMALL ? 30 : 38, y + (SCR_ROW_H - 2 * FONT_GET_HEIGHT) / 2, 2,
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

// ---- RF values ---------------------------------------------------------------
float rf_swr(complexf g) {
  float x = abs(g);
  if (x >= 0.999f) return 99.f;
  return (1 + x) / (1 - x);
}

void rf_z(complexf g, float *r, float *x) {
  float re = g.real(), im = g.imag();
  float d = 50.f / ((1 - re) * (1 - re) + im * im);
  *r = ((1 + re) * (1 - re) - im * im) * d;
  *x = 2 * im * d;
}

uint16_t swr_color(float s) {
  if (s <= 1.5f) return SCR_GOOD;
  if (s <= 2.0f) return SCR_ACCENT;
  if (s <= 3.0f) return SCR_WARN;
  return SCR_BAD;
}

void fmt_mhz(char *buf, int len, int64_t hz) {
  int32_t khz = (int32_t)((hz + 500) / 1000);
  chsnprintf(buf, len, "%d.%03d", (int)(khz / 1000), (int)(khz % 1000));
}

void fmt_swr(char *buf, int len, float s) {
  if (s >= 9.95f) chsnprintf(buf, len, ">9.9");
  else            chsnprintf(buf, len, "%.2f", s);
}

// Five squares and a word, then the SWR range the word stands for, so that
// "GOOD" also says what it means.
void scr_rating(int x, int y, float st) {
  static const char *const rating[] = { "", T_RATING_BAD, T_RATING_POOR, T_RATING_FAIR, T_RATING_GOOD, T_RATING_EXCELLENT };
  static const char *const range[] = { "", ">3", "<3", "<2", "<1.5", "<1.2" };
  int squares = st <= 1.2f ? 5 : st <= 1.5f ? 4 : st <= 2.0f ? 3 : st <= 3.0f ? 2 : 1;
  uint16_t c = swr_color(st);
  int w = 0;   // the widest word depends on the language
  for (int i = 1; i <= 5; i++) { int t = scr_text_width(rating[i], 1); if (t > w) w = t; }
  const int step = SCR_RATE_SQ + SCR_RATE_SQ / 3, tx = 5 * step + SCR_RATE_SQ / 2;
  const int gap = scr_text_width(" ", 1);
  const int rw = scr_text_width("<1.5", 1);
  ili9341_fill(x, y, tx + w + gap + rw, SCR_RATE_SQ, SCR_BG);
  for (int i = 0; i < 5; i++)
    ili9341_fill(x + i * step, y, SCR_RATE_SQ, SCR_RATE_SQ, i < squares ? c : SCR_OFF);
  int ty = y + (SCR_RATE_SQ - FONT_GET_HEIGHT) / 2;
  scr_text(rating[squares], x + tx, ty, c, SCR_BG);
  scr_text(range[squares], x + tx + scr_text_width(rating[squares], 1) + gap, ty, SCR_DIM, SCR_BG);
}

void scr_cal_label(int right) {
  int st = ui_cal_state();
  const char *s = st == 1 ? T_CAL_OK : st == 2 ? T_CAL_RANGE : T_NO_CAL;
  int w = scr_text_width(T_CAL_RANGE, 1), t;   // widest of the three, per language
  if ((t = scr_text_width(T_CAL_OK, 1)) > w) w = t;
  if ((t = scr_text_width(T_NO_CAL, 1)) > w) w = t;
  ili9341_fill(right - w, 2, w, SCR_BAR_H - 4, SCR_BAR);
  scr_text(s, right - scr_text_width(s, 1), SCR_BAR_TY, st == 1 ? SCR_GOOD : SCR_WARN, SCR_BAR);
}
