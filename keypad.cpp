/*
 * Number pad for the NanoVNA V2 Plus4: frequencies and lengths typed in.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 *
 *   7 8 9 DEL
 *   4 5 6 CLR
 *   1 2 3 .
 *   0
 *   CANCEL        OK
 * Jog press: OK. Long press: CANCEL.
 */
#include <string.h>
#include "common.hpp"
#include "globals.hpp"
#include "ili9341.hpp"
#include "Font.h"
#include "plot.hpp"
#include "ui.hpp"
#include "keypad.hpp"
#include "screen.hpp"
#include "lang.hpp"
#include <mculib/printf.hpp>

using UIHW::UIEvent;

#define X0       8
#if !SCR_SMALL
#define ENTRY_Y  34
#define HINT_Y   78
#define GRID_Y   96
#else
#define ENTRY_Y  26
#define HINT_Y   52
#define GRID_Y   64
#endif
#define CELL_W   (LCD_WIDTH / 4)
#define CELL_H   ((SCR_KEY_Y - GRID_Y) / 4)
#define MAXLEN   10

static const char *const cells[4][4] = {
  { "7", "8", "9", T_KEY_DEL },
  { "4", "5", "6", T_KEY_CLR },
  { "1", "2", "3", "."   },
  { "0", "",  "",  ""    },
};

static const char    *kp_title, *kp_unit;
static int8_t         kp_dec;
static int64_t        kp_min, kp_max, kp_now;
static keypad_done_fn kp_done;
static char           kp_buf[MAXLEN + 1];
static uint8_t        kp_len;

static int64_t pow10i(int n) { int64_t p = 1; while (n-- > 0) p *= 10; return p; }

// "7.1" from 7100000 with 6 decimals: trailing zeros dropped
static void fmt_fixed(char *buf, int len, int64_t v, int dec) {
  int64_t p = pow10i(dec);
  int64_t ip = v / p, fp = v % p;
  char frac[12];
  int n = 0;
  for (int i = dec - 1; i >= 0; i--) frac[n++] = '0' + (int)(fp / pow10i(i) % 10);
  while (n > 0 && frac[n - 1] == '0') n--;
  frac[n] = 0;
  if (n) chsnprintf(buf, len, "%d.%s", (int)ip, frac);
  else chsnprintf(buf, len, "%d", (int)ip);
}

// -1 if the text is not a number
static int64_t parse(void) {
  if (kp_len == 0 || (kp_len == 1 && kp_buf[0] == '.')) return -1;
  int64_t ip = 0, fp = 0;
  int nf = -1;
  for (int i = 0; i < kp_len; i++) {
    char c = kp_buf[i];
    if (c == '.') { nf = 0; continue; }
    if (nf < 0) ip = ip * 10 + (c - '0');
    else { fp = fp * 10 + (c - '0'); nf++; }
  }
  if (nf < 0) nf = 0;
  return ip * pow10i(kp_dec) + fp * pow10i(kp_dec - nf);
}

static void draw_cell(int r, int c, bool pressed) {
  const char *t = cells[r][c];
  int x = c * CELL_W, y = GRID_Y + r * CELL_H;
  int w = CELL_W - 2;
  ili9341_fill(x, y, w + 2, CELL_H, SCR_BG);
  if (!t[0]) return;
  uint16_t bg = pressed ? SCR_ACCENT : SCR_KEY;
  uint16_t fg = pressed ? SCR_BG : (t[1] ? SCR_ACCENT : SCR_TEXT);
  ili9341_fill(x + 1, y + 1, w, CELL_H - 3, bg);
  int scale = t[1] ? 1 : 2;
  int tw = scr_text_width(t, scale);
  int ty = y + (CELL_H - 2 - scale * FONT_GET_HEIGHT) / 2;
  if (scale == 1) scr_text(t, x + 1 + (w - tw) / 2, ty, fg, bg);
  else scr_text_scaled(t, x + 1 + (w - tw) / 2, ty, 2, fg, bg);
}

static void draw_entry(const char *error) {
  char buf[48];
  ili9341_fill(0, ENTRY_Y, LCD_WIDTH, GRID_Y - ENTRY_Y - 2, SCR_BG);
  int x = X0;
  if (kp_len) {
    kp_buf[kp_len] = 0;
    x = scr_text_scaled(kp_buf, X0, ENTRY_Y, 3, SCR_TEXT, SCR_BG);
  } else {
    fmt_fixed(buf, sizeof(buf), kp_now, kp_dec);
    x = scr_text_scaled(buf, X0, ENTRY_Y, 3, SCR_GRID, SCR_BG);
  }
  ili9341_fill(x + 2, ENTRY_Y, 3, 3 * FONT_GET_HEIGHT, SCR_ACCENT);     // cursor
  scr_text(kp_unit, x + 12, ENTRY_Y + 2 * FONT_GET_HEIGHT, SCR_DIM, SCR_BG);
  if (error) {
    scr_text(error, X0, HINT_Y, SCR_BAD, SCR_BG);
    return;
  }
  char a[16], b[16];
  fmt_fixed(a, sizeof(a), kp_min, kp_dec);
  fmt_fixed(b, sizeof(b), kp_max, kp_dec);
  chsnprintf(buf, sizeof(buf), T_FROM_TO_FMT, a, b, kp_unit);
  scr_text(buf, X0, HINT_Y, SCR_DIM, SCR_BG);
}

void keypad_open(const char *title, const char *unit, int decimals,
                 int64_t min, int64_t max, int64_t now, keypad_done_fn done) {
  kp_title = title; kp_unit = unit; kp_dec = decimals;
  kp_min = min; kp_max = max; kp_now = now < 0 ? 0 : now; kp_done = done;
  kp_len = 0;
  ui_keypad_shown();
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  scr_bar(title);
  draw_entry(nullptr);
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < 4; c++) draw_cell(r, c, false);
  scr_key(0, T_KEY_CANCEL, false);
  scr_key(1, "", false);
  scr_key(2, T_KEY_OK, true);
  scr_key(3, "", false);
}

static void press(const char *t) {
  // by cell, not by text: the labels are translated
  if (t == cells[0][3]) {
    if (kp_len) kp_len--;
  } else if (t == cells[1][3]) {
    kp_len = 0;
  } else if (kp_len < MAXLEN) {
    const char *dot = nullptr;
    for (int i = 0; i < kp_len; i++) if (kp_buf[i] == '.') dot = &kp_buf[i];
    if (t[0] == '.') {
      if (dot || kp_dec == 0) return;
    } else if (dot && (&kp_buf[kp_len] - dot) > kp_dec) {
      return;                                   // no more decimals than the unit has
    }
    kp_buf[kp_len++] = t[0];
  }
  draw_entry(nullptr);
}

static void finish(bool ok) {
  if (ok) {
    int64_t v = parse();
    if (v < 0) { ui_keypad_closed(); return; }  // nothing typed: keep the value
    if (v < kp_min || v > kp_max) {
      draw_entry(T_OUT_OF_RANGE);
      return;
    }
    kp_done(v);
  }
  ui_keypad_closed();
}

void keypad_process(UIEvent evt) {
  if (evt.isLeverLongPress()) { finish(false); return; }
  if (evt.isLeverClick())     { finish(true); return; }
  if (!evt.isTouchPress()) return;
  int x, y;
  if (!touch_position(&x, &y)) return;
  int k = scr_key_at(x, y);
  if (k == 0) { finish(false); return; }
  if (k == 2) { finish(true); return; }
  if (k >= 0) return;
  if (y < GRID_Y || y >= GRID_Y + 4 * CELL_H) return;
  int r = (y - GRID_Y) / CELL_H, c = x / CELL_W;
  if (c > 3 || !cells[r][c][0]) return;
  draw_cell(r, c, true);
  press(cells[r][c]);
  draw_cell(r, c, false);
}
