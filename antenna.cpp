/*
 * Antenna Check screen for the NanoVNA V2 Plus4.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 *
 * Layout idea inspired by NanoVNA-DipStick (HamRadioDude); the code is our own.
 *
 * One screen, 480x320 landscape:
 *   left:   SWR at the target frequency (large), rating, best SWR and where,
 *           R+jX at the target, 2:1 bandwidth, SWR at the band edges,
 *           and a lengthen/shorten hint;
 *   right:  SWR chart of the band with some margin on both sides;
 *   bottom: soft keys BAND-, BAND+, CENTER, MENU.
 * The jog moves the target, a tap on the chart puts the target there.
 */
#include <math.h>
#include <string.h>
#include "common.hpp"
#include "globals.hpp"
#include "ili9341.hpp"
#include "Font.h"
#include "plot.hpp"
#include "ui.hpp"
#include "antenna.hpp"
#include <mculib/printf.hpp>

using UIHW::UIEvent;

const ham_band_t ham_bands[] = {
  {   1810000,   2000000, "160m" },
  {   3500000,   3800000, "80m"  },
  {   5351500,   5366500, "60m"  },
  {   7000000,   7200000, "40m"  },
  {  10100000,  10150000, "30m"  },
  {  14000000,  14350000, "20m"  },
  {  18068000,  18168000, "17m"  },
  {  21000000,  21450000, "15m"  },
  {  24890000,  24990000, "12m"  },
  {  28000000,  29700000, "10m"  },
  {  50000000,  54000000, "6m"   },
  { 144000000, 146000000, "2m"   },
  { 430000000, 440000000, "70cm" },
};
const int ham_bands_count = sizeof(ham_bands) / sizeof(ham_bands[0]);

// ---- colours -------------------------------------------------------------
#define AC_BG        RGB565(  0,   0,   0)
#define AC_BAR       RGB565( 28,  28,  28)
#define AC_KEY       RGB565( 45,  45,  45)
#define AC_TEXT      RGB565(235, 235, 235)
#define AC_DIM       RGB565(150, 150, 150)
#define AC_ACCENT    RGB565(255, 200,   0)
#define AC_GOOD      RGB565( 60, 220, 120)
#define AC_WARN      RGB565(255, 140,   0)
#define AC_BAD       RGB565(255,  60,  60)
#define AC_SHADE     RGB565( 24,  20,   0)
#define AC_GRID      RGB565( 70,  70,  70)
#define AC_LINE21    RGB565( 60, 170, 110)
#define AC_TRACE     RGB565(255, 220,   0)

// ---- layout --------------------------------------------------------------
#define BAR_H        24
#define PANEL_X      8
#define VALUE_X      104
#define PANEL_W      (CHART_X - 12)
#define CHART_X      232
#define CHART_Y      30
#define CHART_W      240
#define CHART_H      230
#define CHART_SWR_MAX 5.0f
#define KEY_Y        284
#define KEY_H        36
#define KEY_W        120
#define BIG_SCALE    5
#define BIG_Y        44
#define ROW_Y0       128
#define ROW_H        22
#define HINT_Y       244

// ---- state ---------------------------------------------------------------
static int8_t   ac_band = 5;          // 20m by default
static int64_t  ac_target;            // Hz
static uint8_t  ac_skip;              // sweeps to ignore after a change
static bool     ac_valid;             // a full sweep of this band is in

// ---- small helpers -------------------------------------------------------
static float gamma_swr(complexf g) {
  float x = abs(g);
  if (x >= 0.999f) return 99.f;
  return (1 + x) / (1 - x);
}

static void gamma_z(complexf g, float *r, float *x) {
  float re = g.real(), im = g.imag();
  float d = 50.f / ((1 - re) * (1 - re) + im * im);
  *r = ((1 + re) * (1 - re) - im * im) * d;
  *x = 2 * im * d;
}

static int text_width(const char *s, int scale) {
  int w = 0;
  while (*s) w += FONT_GET_WIDTH((uint8_t)*s++) * scale;
  return w;
}

static void text(const char *s, int x, int y, uint16_t fg, uint16_t bg) {
  ili9341_set_foreground(fg);
  ili9341_set_background(bg);
  ili9341_drawstring(s, x, y);
}

// Scaled text drawn one font row at a time, so it never needs more than
// 8*scale*scale pixels of the SPI buffer (ili9341_drawstring_size needs the
// whole character, which overflows the buffer above scale 3).
static int text_scaled(const char *s, int x, int y, int scale, uint16_t fg, uint16_t bg) {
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

// "14.175" (kHz resolution)
static void fmt_mhz(char *buf, int len, int64_t hz) {
  int32_t khz = (int32_t)((hz + 500) / 1000);
  chsnprintf(buf, len, "%d.%03d", (int)(khz / 1000), (int)(khz % 1000));
}

static void fmt_swr(char *buf, int len, float s) {
  if (s >= 9.95f) chsnprintf(buf, len, ">9.9");
  else            chsnprintf(buf, len, "%.2f", s);
}

static uint16_t swr_color(float s) {
  if (s <= 1.5f) return AC_GOOD;
  if (s <= 2.0f) return AC_ACCENT;
  if (s <= 3.0f) return AC_WARN;
  return AC_BAD;
}

// ---- sweep data ----------------------------------------------------------
static int points(void) { return sweep_points; }

static int64_t f_at(int i) { return ui_frequency_at(i); }

// Reflection coefficient at frequency f, interpolated between the points.
static complexf gamma_at(int64_t f) {
  int n = points();
  int64_t f0 = f_at(0), f1 = f_at(n - 1);
  if (f <= f0) return measured[0][0];
  if (f >= f1) return measured[0][n - 1];
  float pos = (float)(f - f0) * (n - 1) / (float)(f1 - f0);
  int i = (int)pos;
  if (i >= n - 1) return measured[0][n - 1];
  float t = pos - i;
  return measured[0][i] * (1 - t) + measured[0][i + 1] * t;
}

static float swr_at_index(int i) { return gamma_swr(measured[0][i]); }

// Frequency where the SWR crosses 2.0 between points a and b (adjacent).
static int64_t cross21(int a, int b) {
  float sa = swr_at_index(a), sb = swr_at_index(b);
  float t = (sa == sb) ? 0.f : (2.0f - sa) / (sb - sa);
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  return f_at(a) + (int64_t)((f_at(b) - f_at(a)) * t);
}

// ---- drawing -------------------------------------------------------------
static void draw_key(int i, const char *label, bool primary) {
  int x = i * KEY_W;
  uint16_t bg = primary ? AC_ACCENT : AC_KEY;
  uint16_t fg = primary ? AC_BG : AC_ACCENT;
  ili9341_fill(x + 2, KEY_Y, KEY_W - 4, KEY_H - 2, bg);
  text(label, x + (KEY_W - text_width(label, 1)) / 2, KEY_Y + (KEY_H - FONT_GET_HEIGHT) / 2, fg, bg);
}

static void draw_bar(void) {
  ili9341_fill(0, 0, LCD_WIDTH, BAR_H, AC_BAR);
  text("ANTENNA CHECK", PANEL_X, 7, AC_ACCENT, AC_BAR);
  char buf[16];
  chsnprintf(buf, sizeof(buf), "BAND %s", ham_bands[ac_band].name);
  text(buf, 220, 7, AC_TEXT, AC_BAR);
  if (cal_status & CALSTAT_APPLY) text("CAL OK", 400, 7, AC_GOOD, AC_BAR);
  else                            text("NO CAL", 400, 7, AC_WARN, AC_BAR);
}

static const char *const row_labels[] = {
  "BEST SWR", "Z AT TARGET", "2:1 WIDTH", "BAND EDGES", "TARGET"
};

static void draw_frame(void) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, AC_BG);
  draw_bar();
  text("SWR AT TARGET", PANEL_X, 30, AC_DIM, AC_BG);
  for (int i = 0; i < 5; i++)
    text(row_labels[i], PANEL_X, ROW_Y0 + i * ROW_H, AC_DIM, AC_BG);
  ili9341_fill(PANEL_X, ROW_Y0 - 6, PANEL_W - PANEL_X, 1, AC_GRID);
  ili9341_fill(PANEL_X, HINT_Y - 6, PANEL_W - PANEL_X, 1, AC_GRID);
  draw_key(0, S_LARROW " BAND", false);
  draw_key(1, "BAND " S_RARROW, false);
  draw_key(2, "CENTER", false);
  draw_key(3, "MENU", true);
}

static void draw_row(int i, const char *value, uint16_t fg) {
  int y = ROW_Y0 + i * ROW_H;
  ili9341_fill(VALUE_X, y, PANEL_W - VALUE_X, FONT_STR_HEIGHT, AC_BG);
  text(value, VALUE_X, y, fg, AC_BG);
}

// The chart is drawn one column at a time into the SPI buffer: no flicker
// and no frame buffer in RAM.
static void draw_chart(int best_i) {
  int n = points();
  int64_t f0 = f_at(0), f1 = f_at(n - 1);
  if (f1 <= f0) return;
  const ham_band_t *b = &ham_bands[ac_band];
  auto col_of = [&](int64_t f) -> int {
    return (int)((f - f0) * (CHART_W - 1) / (f1 - f0));
  };
  auto y_of = [](float s) -> int {
    if (s > CHART_SWR_MAX) s = CHART_SWR_MAX;
    if (s < 1.f) s = 1.f;
    return CHART_H - 1 - (int)((s - 1.f) * (CHART_H - 1) / (CHART_SWR_MAX - 1.f));
  };
  int c_lo = col_of(b->start), c_hi = col_of(b->stop);
  int c_t = col_of(ac_target);
  int c_dip = (ac_valid && best_i >= 0) ? col_of(f_at(best_i)) : -1;
  int y2 = y_of(2.f), y3 = y_of(3.f), y4 = y_of(4.f);
  int y_prev = -1;

  for (int c = 0; c < CHART_W; c++) {
    uint16_t *buf = ili9341_spi_buffer;
    bool in_band = c >= c_lo && c <= c_hi;
    uint16_t bg = in_band ? AC_SHADE : AC_BG;
    for (int y = 0; y < CHART_H; y++) buf[y] = bg;
    // grid: SWR 3 and 4 dotted, 2:1 dashed
    if ((c & 3) == 0) { buf[y3] = AC_GRID; buf[y4] = AC_GRID; }
    if ((c & 7) < 4) buf[y2] = AC_LINE21;
    // frame
    if (c == 0 || c == CHART_W - 1)
      for (int y = 0; y < CHART_H; y++) buf[y] = AC_GRID;
    buf[0] = AC_GRID; buf[CHART_H - 1] = AC_GRID;
    // band edges, target, dip
    if (c == c_lo || c == c_hi)
      for (int y = 0; y < CHART_H; y++) buf[y] = AC_ACCENT;
    if (c == c_t)
      for (int y = 0; y < CHART_H; y++) if ((y & 7) < 4) buf[y] = AC_ACCENT;
    if (c == c_dip)
      for (int y = 0; y < CHART_H; y++) buf[y] = AC_TEXT;
    // trace
    if (ac_valid) {
      float pos = (float)c * (n - 1) / (CHART_W - 1);
      int i = (int)pos;
      float t = pos - i;
      float s = (i >= n - 1) ? swr_at_index(n - 1)
                             : swr_at_index(i) * (1 - t) + swr_at_index(i + 1) * t;
      int y = y_of(s);
      int ya = y, yb = y;
      if (y_prev >= 0) { ya = y_prev < y ? y_prev : y; yb = y_prev < y ? y : y_prev; }
      for (int k = ya; k <= yb + 1 && k < CHART_H; k++) buf[k] = AC_TRACE;
      y_prev = y;
    }
    ili9341_bulk(CHART_X + c, CHART_Y, 1, CHART_H);
  }

  char buf[16];
  ili9341_fill(CHART_X, CHART_Y + CHART_H + 2, CHART_W, FONT_STR_HEIGHT, AC_BG);
  fmt_mhz(buf, sizeof(buf), f0);
  text(buf, CHART_X, CHART_Y + CHART_H + 2, AC_DIM, AC_BG);
  fmt_mhz(buf, sizeof(buf), f1);
  text(buf, CHART_X + CHART_W - text_width(buf, 1), CHART_Y + CHART_H + 2, AC_DIM, AC_BG);
  text("MHz", CHART_X + (CHART_W - text_width("MHz", 1)) / 2, CHART_Y + CHART_H + 2, AC_DIM, AC_BG);
  text("2:1", CHART_X - 24, CHART_Y + y2 - FONT_GET_HEIGHT / 2, AC_LINE21, AC_BG);
}

static void draw_values(void) {
  char buf[40], a[12], b2[12];
  int n = points();

  // clear the variable areas
  ili9341_fill(PANEL_X, BIG_Y, PANEL_W - PANEL_X, FONT_GET_HEIGHT * BIG_SCALE + 22, AC_BG);
  ili9341_fill(PANEL_X, HINT_Y, PANEL_W - PANEL_X, KEY_Y - HINT_Y - 2, AC_BG);

  // target row is known even without data
  fmt_mhz(a, sizeof(a), ac_target);
  chsnprintf(buf, sizeof(buf), "%s MHz", a);
  draw_row(4, buf, AC_ACCENT);

  if (!ac_valid || n < 2) {
    text("measuring...", PANEL_X, BIG_Y + 20, AC_DIM, AC_BG);
    for (int i = 0; i < 4; i++) draw_row(i, "", AC_TEXT);
    draw_chart(-1);
    return;
  }

  // best SWR over the whole sweep
  int best_i = 0;
  float best = swr_at_index(0);
  for (int i = 1; i < n; i++) {
    float s = swr_at_index(i);
    if (s < best) { best = s; best_i = i; }
  }

  // SWR at the target, large, with rating
  complexf gt = gamma_at(ac_target);
  float st = gamma_swr(gt);
  fmt_swr(buf, sizeof(buf), st);
  int x = text_scaled(buf, PANEL_X, BIG_Y, BIG_SCALE, swr_color(st), AC_BG);
  (void)x;
  int squares = st <= 1.2f ? 5 : st <= 1.5f ? 4 : st <= 2.0f ? 3 : st <= 3.0f ? 2 : 1;
  static const char *const rating[] = { "", "BAD", "POOR", "FAIR", "GOOD", "EXCELLENT" };
  int ry = BIG_Y + FONT_GET_HEIGHT * BIG_SCALE + 8;
  for (int i = 0; i < 5; i++)
    ili9341_fill(PANEL_X + i * 16, ry, 12, 12, i < squares ? swr_color(st) : AC_KEY);
  text(rating[squares], PANEL_X + 90, ry + 1, swr_color(st), AC_BG);

  // best SWR and where
  fmt_swr(a, sizeof(a), best);
  fmt_mhz(b2, sizeof(b2), f_at(best_i));
  bool dip_at_edge = (best_i == 0 || best_i == n - 1);
  chsnprintf(buf, sizeof(buf), "%s @ %s", a, b2);
  draw_row(0, buf, dip_at_edge ? AC_WARN : swr_color(best));

  // impedance at the target
  float r, xr;
  gamma_z(gt, &r, &xr);
  if (r > 9999.f || r < -9999.f) chsnprintf(buf, sizeof(buf), "open?");
  else {
    float ax = xr < 0 ? -xr : xr;
    char sign = xr < 0 ? '-' : '+';
    // mculib's printf ignores "%.0f": print large values as integers
    if (r < 100.f && ax < 100.f) chsnprintf(buf, sizeof(buf), "%.1f %cj%.1f " S_OHM, r, sign, ax);
    else chsnprintf(buf, sizeof(buf), "%d %cj%d " S_OHM, (int)(r + 0.5f), sign, (int)(ax + 0.5f));
  }
  draw_row(1, buf, AC_TEXT);

  // 2:1 bandwidth around the dip
  if (best > 2.0f) {
    draw_row(2, "none", AC_WARN);
  } else {
    int lo = best_i, hi = best_i;
    while (lo > 0 && swr_at_index(lo - 1) <= 2.0f) lo--;
    while (hi < n - 1 && swr_at_index(hi + 1) <= 2.0f) hi++;
    int64_t flo = lo > 0 ? cross21(lo - 1, lo) : f_at(0);
    int64_t fhi = hi < n - 1 ? cross21(hi, hi + 1) : f_at(n - 1);
    int32_t khz = (int32_t)((fhi - flo + 500) / 1000);
    const char *more = (lo == 0 || hi == n - 1) ? ">" : "";
    if (khz < 1000) chsnprintf(buf, sizeof(buf), "%s%d kHz", more, (int)khz);
    else chsnprintf(buf, sizeof(buf), "%s%d.%02d MHz", more, (int)(khz / 1000), (int)((khz % 1000) / 10));
    draw_row(2, buf, AC_TEXT);
  }

  // SWR at the band edges
  const ham_band_t *b = &ham_bands[ac_band];
  float s_lo = gamma_swr(gamma_at(b->start)), s_hi = gamma_swr(gamma_at(b->stop));
  fmt_swr(a, sizeof(a), s_lo);
  fmt_swr(b2, sizeof(b2), s_hi);
  chsnprintf(buf, sizeof(buf), "%s  /  %s", a, b2);
  draw_row(3, buf, AC_TEXT);

  // lengthen / shorten hint. Resonance scales about as 1/length.
  int64_t f_dip = f_at(best_i);
  int64_t step = f_at(1) - f_at(0);
  const char *hint;
  char detail[40];
  detail[0] = 0;
  uint16_t hc = AC_ACCENT;
  if (best > 3.0f) {
    hint = "NO CLEAR DIP";
    hc = AC_WARN;
    chsnprintf(detail, sizeof(detail), "best SWR in sweep %s", a);
  } else if (best_i == 0) {
    hint = "SHORTEN";
    chsnprintf(detail, sizeof(detail), "dip below the sweep");
  } else if (best_i == n - 1) {
    hint = "LENGTHEN";
    chsnprintf(detail, sizeof(detail), "dip above the sweep");
  } else {
    int64_t diff = f_dip - ac_target;
    int64_t adiff = diff < 0 ? -diff : diff;
    if (adiff <= step) {
      hint = "ON TARGET";
      hc = AC_GOOD;
    } else {
      float pct = ((float)f_dip / (float)ac_target - 1.f) * 100.f;
      hint = diff < 0 ? "SHORTEN" : "LENGTHEN";
      int32_t dk = (int32_t)((adiff + 500) / 1000);
      chsnprintf(detail, sizeof(detail), "%.1f%%  (dip %d kHz %s)",
                 pct < 0 ? -pct : pct, (int)dk, diff < 0 ? "low" : "high");
    }
  }
  text_scaled(hint, PANEL_X, HINT_Y, 2, hc, AC_BG);
  if (detail[0]) text(detail, PANEL_X, HINT_Y + 2 * FONT_GET_HEIGHT + 6, AC_DIM, AC_BG);

  draw_chart(best_i);
}

// ---- band handling -------------------------------------------------------
static void select_band(int idx) {
  if (idx < 0) idx = ham_bands_count - 1;
  if (idx >= ham_bands_count) idx = 0;
  ac_band = idx;
  const ham_band_t *b = &ham_bands[idx];
  int64_t w = b->stop - b->start;
  int64_t lo = b->start - w / 2, hi = b->stop + w / 2;
  if (lo < FREQUENCY_MIN) lo = FREQUENCY_MIN;
  ui_set_sweep_range(lo, hi);
  ac_target = (b->start + b->stop) / 2;
  ac_valid = false;
  ac_skip = 1;   // the next completed sweep may still hold old points
  draw_bar();
  draw_values();
}

// Pick the band the current sweep is in, so entering keeps the user's band.
static int band_of_sweep(void) {
  int n = points();
  int64_t mid = (f_at(0) + f_at(n - 1)) / 2;
  for (int i = 0; i < ham_bands_count; i++)
    if (mid >= ham_bands[i].start - (int64_t)(ham_bands[i].stop - ham_bands[i].start) &&
        mid <= ham_bands[i].stop  + (int64_t)(ham_bands[i].stop - ham_bands[i].start))
      return i;
  return ac_band;
}

void antenna_enter(void) {
  int b = band_of_sweep();
  draw_frame();
  select_band(b);
}

void antenna_on_sweep(void) {
  if (ac_skip) { ac_skip--; return; }
  ac_valid = true;
  draw_bar();
  draw_values();
}

static void move_target(int64_t f) {
  int n = points();
  int64_t f0 = f_at(0), f1 = f_at(n - 1);
  if (f < f0) f = f0;
  if (f > f1) f = f1;
  ac_target = f;
  draw_values();
}

void antenna_process(UIEvent evt) {
  if (evt.isLeverClick() || evt.isLeverLongPress()) {
    ui_antenna_exit();
    return;
  }
  if (evt.isJog()) {
    int64_t step = f_at(1) - f_at(0);
    if (evt.isTick()) step *= 5;
    move_target(ac_target + (evt.isJogLeft() ? -step : step));
    return;
  }
  if (evt.isTouchPress()) {
    int x, y;
    if (!touch_position(&x, &y)) return;
    if (y >= KEY_Y) {
      switch (x / KEY_W) {
      case 0: select_band(ac_band - 1); break;
      case 1: select_band(ac_band + 1); break;
      case 2: move_target(((int64_t)ham_bands[ac_band].start + ham_bands[ac_band].stop) / 2); break;
      default: ui_antenna_exit(); break;
      }
      return;
    }
    if (x >= CHART_X && x < CHART_X + CHART_W && y >= CHART_Y && y < CHART_Y + CHART_H) {
      int n = points();
      int64_t f0 = f_at(0), f1 = f_at(n - 1);
      move_target(f0 + (f1 - f0) * (x - CHART_X) / (CHART_W - 1));
    }
  }
}
