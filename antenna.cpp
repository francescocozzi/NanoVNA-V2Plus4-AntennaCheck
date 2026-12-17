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
 * One screen, 480x320 or 320x240 landscape:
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
#include "screen.hpp"
#include "lang.hpp"
#include "keypad.hpp"
#include "calwiz.hpp"
#include <mculib/printf.hpp>

using UIHW::UIEvent;

// Every preset with the regions it applies to. Ham band edges follow the
// IARU band plans of each region; national rules may be narrower.
#define R1 1
#define R2 2
#define R3 4
#define RA (R1 | R2 | R3)
typedef struct {
  uint32_t start, stop;
  const char *name;
  uint8_t group, regions;
} band_def_t;
static const band_def_t band_defs[] = {
  {   1810000,   2000000, "160m",   BG_HF,    R1 },
  {   1800000,   2000000, "160m",   BG_HF,    R2 | R3 },
  {   3500000,   3800000, "80m",    BG_HF,    R1 },
  {   3500000,   4000000, "80m",    BG_HF,    R2 },
  {   3500000,   3900000, "80m",    BG_HF,    R3 },
  {   5351500,   5366500, "60m",    BG_HF,    R1 | R3 },
  {   5330500,   5406500, "60m",    BG_HF,    R2 },
  {   7000000,   7200000, "40m",    BG_HF,    R1 | R3 },
  {   7000000,   7300000, "40m",    BG_HF,    R2 },
  {  10100000,  10150000, "30m",    BG_HF,    RA },
  {  14000000,  14350000, "20m",    BG_HF,    RA },
  {  18068000,  18168000, "17m",    BG_HF,    RA },
  {  21000000,  21450000, "15m",    BG_HF,    RA },
  {  24890000,  24990000, "12m",    BG_HF,    RA },
  {  28000000,  29700000, "10m",    BG_HF,    RA },
  {  50000000,  52000000, "6m",     BG_VUHF,  R1 },
  {  50000000,  54000000, "6m",     BG_VUHF,  R2 | R3 },
  {  70000000,  70500000, "4m",     BG_VUHF,  R1 },
  { 144000000, 146000000, "2m",     BG_VUHF,  R1 },
  { 144000000, 148000000, "2m",     BG_VUHF,  R2 | R3 },
  { 222000000, 225000000, "1.25m",  BG_VUHF,  R2 },
  { 430000000, 440000000, "70cm",   BG_VUHF,  R1 | R3 },
  { 420000000, 450000000, "70cm",   BG_VUHF,  R2 },
  { 902000000, 928000000, "33cm",   BG_VUHF,  R2 },
  {1240000000,1300000000, "23cm",   BG_VUHF,  RA },
  // other services, in every region (a European may check a US antenna)
  {  26965000,  27405000, "CB",       BG_OTHER, RA },
  { 118000000, 137000000, "Airband",  BG_OTHER, RA },
  { 151820000, 154600000, "MURS",     BG_OTHER, RA },
  { 156000000, 162025000, T_BAND_MARINE, BG_OTHER, RA },
  { 446000000, 446200000, "PMR",      BG_OTHER, RA },
  { 462550000, 467725000, "GMRS/FRS", BG_OTHER, RA },
  // LoRa (Meshtastic, sensors) and ADS-B receivers
  { 433050000, 434790000, "LoRa433",  BG_LORA,  RA },
  { 863000000, 870000000, "LoRa868",  BG_LORA,  RA },
  { 902000000, 928000000, "LoRa915",  BG_LORA,  RA },
  { 968000000, 988000000, "ADSB978",  BG_LORA,  RA },
  {1080000000,1100000000, "ADSB1090", BG_LORA,  RA },
};

ham_band_t ham_bands[HAM_BANDS_MAX];
int ham_bands_count, ham_bands_ham;
static int8_t region = 1;

static void build_bands(void) {
  int n = 0;
  // group by group, keeping the order of band_defs inside each group
  for (int g = 0; g < BG_COUNT; g++)
    for (const band_def_t &d : band_defs)
      if (d.group == g && (d.regions & (1 << (region - 1))) && n < HAM_BANDS_MAX)
        ham_bands[n++] = { d.start, d.stop, d.name, d.group };
  ham_bands_count = n;
  ham_bands_ham = band_group_first(BG_OTHER);
}

int band_group_first(int g) {
  int i = 0;
  while (i < ham_bands_count && ham_bands[i].group < g) i++;
  return i;
}

int band_group_count(int g) {
  int n = 0;
  for (int i = 0; i < ham_bands_count; i++) n += ham_bands[i].group == g;
  return n;
}

int band_region(void) { return region; }

// ---- colours (chart only; the rest is in screen.hpp) --------------------
#define AC_SHADE     RGB565( 24,  20,   0)
#define AC_LINE21    RGB565( 60, 170, 110)
#define AC_TRACE     RGB565(255, 220,   0)

// ---- layout --------------------------------------------------------------
#if !SCR_SMALL
#define PANEL_X      8
#define VALUE_X      104
#define PANEL_W      (CHART_X - 12)
#define CHART_X      232
#define CHART_Y      30
#define CHART_W      240
#define CHART_H      230
#define BIG_SCALE    5
#define LABEL_Y      30
#define BIG_Y        44
#define ROW_Y0       128
#define ROW_H        22
#define HINT_Y       244
#define BAND_X       220
#define CAL_X        392
#else
#define PANEL_X      6
#define VALUE_X      74
#define PANEL_W      (CHART_X - 8)
#define CHART_X      164
#define CHART_Y      22
#define CHART_W      152
#define CHART_H      170
#define BIG_SCALE    4
#define LABEL_Y      22
#define BIG_Y        32
#define ROW_Y0       84
#define ROW_H        14
#define HINT_Y       160
#define BAND_X       124
#define CAL_X        264
#endif
#define CHART_SWR_MAX 5.0f

// ---- state ---------------------------------------------------------------
static int8_t   ac_band = 5;          // 20m by default
static int64_t  ac_target;            // Hz
static uint8_t  ac_skip;              // sweeps to ignore after a change
static bool     ac_valid;             // a full sweep of this band is in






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

static float swr_at_index(int i) { return rf_swr(measured[0][i]); }

// Frequency where the SWR crosses 2.0 between points a and b (adjacent).
static int64_t cross21(int a, int b) {
  float sa = swr_at_index(a), sb = swr_at_index(b);
  float t = (sa == sb) ? 0.f : (2.0f - sa) / (sb - sa);
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  return f_at(a) + (int64_t)((f_at(b) - f_at(a)) * t);
}

// ---- drawing -------------------------------------------------------------
static void draw_bar(void) {
  scr_bar(T_ANTENNA_CHECK_TITLE);
  char buf[16];
  chsnprintf(buf, sizeof(buf), T_BAND_FMT, ham_bands[ac_band].name);
  scr_text(buf, BAND_X, SCR_BAR_TY, SCR_TEXT, SCR_BAR);
  // tapping this label opens the calibration wizard
  switch (ui_cal_state()) {
  case 1:  scr_text(T_CAL_OK,    CAL_X, SCR_BAR_TY, SCR_GOOD, SCR_BAR); break;
  case 2:  scr_text(T_CAL_RANGE, CAL_X, SCR_BAR_TY, SCR_WARN, SCR_BAR); break;
  default: scr_text(T_NO_CAL,    CAL_X, SCR_BAR_TY, SCR_WARN, SCR_BAR); break;
  }
}

static const char *const row_labels[] = {
  T_BEST_SWR, T_Z_AT_TARGET, T_WIDTH_21, T_BAND_EDGES, T_TARGET
};

static void draw_frame(void) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  draw_bar();
  scr_text(T_SWR_AT_TARGET, PANEL_X, LABEL_Y, SCR_DIM, SCR_BG);
  for (int i = 0; i < 5; i++)
    scr_text(row_labels[i], PANEL_X, ROW_Y0 + i * ROW_H, SCR_DIM, SCR_BG);
  ili9341_fill(PANEL_X, ROW_Y0 - 6, PANEL_W - PANEL_X, 1, SCR_GRID);
  ili9341_fill(PANEL_X, HINT_Y - 6, PANEL_W - PANEL_X, 1, SCR_GRID);
  scr_key(0, S_LARROW " " T_KEY_BAND, false);
  scr_key(1, T_KEY_BAND " " S_RARROW, false);
  scr_key(2, T_KEY_CENTER, false);
  scr_key(3, T_KEY_MENU, true);
}

static void draw_row(int i, const char *value, uint16_t fg) {
  int y = ROW_Y0 + i * ROW_H;
  ili9341_fill(VALUE_X, y, PANEL_W - VALUE_X, FONT_STR_HEIGHT, SCR_BG);
  scr_text(value, VALUE_X, y, fg, SCR_BG);
}

// The target row: its value in a box, to show that a tap types it.
#define BOX_PAD  (SCR_SMALL ? 3 : 4)
static void draw_target_row(const char *value) {
  int y = ROW_Y0 + 4 * ROW_H;
  int x0 = VALUE_X - BOX_PAD, y0 = y - BOX_PAD;
  int h = FONT_GET_HEIGHT + 2 * BOX_PAD;
  ili9341_fill(x0, y0, PANEL_W - x0, h, SCR_BG);
  int w = scr_text_width(value, 1) + 2 * BOX_PAD;
  ili9341_fill(x0, y0, w, 1, SCR_ACCENT);
  ili9341_fill(x0, y0 + h - 1, w, 1, SCR_ACCENT);
  ili9341_fill(x0, y0, 1, h, SCR_ACCENT);
  ili9341_fill(x0 + w - 1, y0, 1, h, SCR_ACCENT);
  scr_text(value, VALUE_X, y, SCR_ACCENT, SCR_BG);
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
    uint16_t bg = in_band ? AC_SHADE : SCR_BG;
    for (int y = 0; y < CHART_H; y++) buf[y] = bg;
    // grid: SWR 3 and 4 dotted, 2:1 dashed
    if ((c & 3) == 0) { buf[y3] = SCR_GRID; buf[y4] = SCR_GRID; }
    if ((c & 7) < 4) buf[y2] = AC_LINE21;
    // frame
    if (c == 0 || c == CHART_W - 1)
      for (int y = 0; y < CHART_H; y++) buf[y] = SCR_GRID;
    buf[0] = SCR_GRID; buf[CHART_H - 1] = SCR_GRID;
    // band edges, target, dip
    if (c == c_lo || c == c_hi)
      for (int y = 0; y < CHART_H; y++) buf[y] = SCR_ACCENT;
    if (c == c_t)
      for (int y = 0; y < CHART_H; y++) if ((y & 7) < 4) buf[y] = SCR_ACCENT;
    if (c == c_dip)
      for (int y = 0; y < CHART_H; y++) buf[y] = SCR_TEXT;
    // trace
    if (ac_valid) {
      float pos = (float)c * (n - 1) / (CHART_W - 1);
      int i = (int)pos;
      float t = pos - i;
      float s = (i >= n - 1) ? swr_at_index(n - 1)
                             : swr_at_index(i) * (1 - t) + swr_at_index(i + 1) * t;
      int y = y_of(s);
      if (y > CHART_H - 3) y = CHART_H - 3;   // keep SWR 1.0 above the frame
      int ya = y, yb = y;
      if (y_prev >= 0) { ya = y_prev < y ? y_prev : y; yb = y_prev < y ? y : y_prev; }
      for (int k = ya; k <= yb + 1 && k < CHART_H; k++) buf[k] = AC_TRACE;
      y_prev = y;
    }
    ili9341_bulk(CHART_X + c, CHART_Y, 1, CHART_H);
  }

  char buf[16];
  ili9341_fill(CHART_X, CHART_Y + CHART_H + 2, CHART_W, FONT_STR_HEIGHT, SCR_BG);
  fmt_mhz(buf, sizeof(buf), f0);
  scr_text(buf, CHART_X, CHART_Y + CHART_H + 2, SCR_DIM, SCR_BG);
  fmt_mhz(buf, sizeof(buf), f1);
  scr_text(buf, CHART_X + CHART_W - scr_text_width(buf, 1), CHART_Y + CHART_H + 2, SCR_DIM, SCR_BG);
  scr_text("MHz", CHART_X + (CHART_W - scr_text_width("MHz", 1)) / 2, CHART_Y + CHART_H + 2, SCR_DIM, SCR_BG);
  scr_text("2:1", CHART_X - scr_text_width("2:1", 1) - 3, CHART_Y + y2 - FONT_GET_HEIGHT / 2, AC_LINE21, SCR_BG);
}

static void draw_values(void) {
  char buf[40], a[12], b2[12];
  int n = points();

  // clear the variable areas
  ili9341_fill(PANEL_X, BIG_Y, PANEL_W - PANEL_X, FONT_GET_HEIGHT * BIG_SCALE + 8 + SCR_RATE_SQ, SCR_BG);
  ili9341_fill(PANEL_X, HINT_Y, PANEL_W - PANEL_X, SCR_KEY_Y - HINT_Y - 2, SCR_BG);

  // target row is known even without data
  fmt_mhz(a, sizeof(a), ac_target);
  chsnprintf(buf, sizeof(buf), "%s MHz", a);
  draw_target_row(buf);

  if (!ac_valid || n < 2) {
    scr_text(T_MEASURING, PANEL_X, BIG_Y + 20, SCR_DIM, SCR_BG);
    for (int i = 0; i < 4; i++) draw_row(i, "", SCR_TEXT);
    draw_chart(-1);
    return;
  }

  // best and worst SWR over the whole sweep
  int best_i = 0;
  float best = swr_at_index(0), worst = best;
  for (int i = 1; i < n; i++) {
    float s = swr_at_index(i);
    if (s < best) { best = s; best_i = i; }
    if (s > worst) worst = s;
  }
  // a nearly flat curve (dummy load, tuner, broadband antenna) has no dip:
  // its minimum is just noise
  bool flat = worst < best * 1.1f + 0.1f;

  // SWR at the target, large, with rating
  complexf gt = gamma_at(ac_target);
  float st = rf_swr(gt);
  fmt_swr(buf, sizeof(buf), st);
  int x = scr_text_scaled(buf, PANEL_X, BIG_Y, BIG_SCALE, swr_color(st), SCR_BG);
  (void)x;
  scr_rating(PANEL_X, BIG_Y + FONT_GET_HEIGHT * BIG_SCALE + (SCR_SMALL ? 5 : 8), st);

  // best SWR and where
  fmt_swr(a, sizeof(a), best);
  fmt_mhz(b2, sizeof(b2), f_at(best_i));
  // a minimum in the first or last 2% of the sweep is the curve still
  // falling towards the edge (plus noise), not a dip inside the sweep
  int edge = n / 50 > 1 ? n / 50 : 1;
  bool dip_low = best_i <= edge, dip_high = best_i >= n - 1 - edge;
  bool dip_at_edge = dip_low || dip_high;
  if (dip_at_edge && !flat)
    chsnprintf(buf, sizeof(buf), "%s %s %s", a, dip_low ? S_LARROW : S_RARROW, T_EDGE);
  else
    chsnprintf(buf, sizeof(buf), "%s @ %s", a, b2);
  draw_row(0, buf, dip_at_edge && !flat ? SCR_WARN : swr_color(best));

  // impedance at the target
  float r, xr;
  rf_z(gt, &r, &xr);
  if (r > 9999.f || r < -9999.f) chsnprintf(buf, sizeof(buf), T_OPEN_Q);
  else {
    float ax = xr < 0 ? -xr : xr;
    char sign = xr < 0 ? '-' : '+';
    // mculib's printf ignores "%.0f": print large values as integers
    if (r < 100.f && ax < 100.f) chsnprintf(buf, sizeof(buf), "%.1f %cj%.1f " S_OHM, r, sign, ax);
    else chsnprintf(buf, sizeof(buf), "%d %cj%d " S_OHM, (int)(r + 0.5f), sign, (int)(ax + 0.5f));
  }
  draw_row(1, buf, SCR_TEXT);

  // 2:1 bandwidth around the dip
  if (best > 2.0f) {
    draw_row(2, T_NONE, SCR_WARN);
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
    draw_row(2, buf, SCR_TEXT);
  }

  // SWR at the band edges
  const ham_band_t *b = &ham_bands[ac_band];
  float s_lo = rf_swr(gamma_at(b->start)), s_hi = rf_swr(gamma_at(b->stop));
  fmt_swr(a, sizeof(a), s_lo);
  fmt_swr(b2, sizeof(b2), s_hi);
  chsnprintf(buf, sizeof(buf), "%s  /  %s", a, b2);
  draw_row(3, buf, SCR_TEXT);

  // lengthen / shorten hint. Resonance scales about as 1/length.
  int64_t f_dip = f_at(best_i);
  int64_t step = f_at(1) - f_at(0);
  const char *hint;
  char detail[40];
  detail[0] = 0;
  uint16_t hc = SCR_ACCENT;
  if (best > 3.0f) {
    hint = T_NO_CLEAR_DIP;
    hc = SCR_WARN;
    chsnprintf(detail, sizeof(detail), T_BEST_SWR_IN_SWEEP_FMT, a);
  } else if (flat) {
    hint = T_FLAT_NO_DIP;
    hc = best <= 1.5f ? SCR_GOOD : SCR_WARN;
    chsnprintf(detail, sizeof(detail), T_SWR_RANGE_FMT, a);
    fmt_swr(b2, sizeof(b2), worst);
    strncat(detail, b2, sizeof(detail) - strlen(detail) - 1);
    strncat(detail, T_OVER_THE_SWEEP, sizeof(detail) - strlen(detail) - 1);
  } else if (dip_low) {
    hint = T_SHORTEN;
    chsnprintf(detail, sizeof(detail), T_DIP_BELOW_START);
  } else if (dip_high) {
    hint = T_LENGTHEN;
    chsnprintf(detail, sizeof(detail), T_DIP_ABOVE_END);
  } else {
    int64_t diff = f_dip - ac_target;
    int64_t adiff = diff < 0 ? -diff : diff;
    if (adiff <= step) {
      hint = T_ON_TARGET;
      hc = SCR_GOOD;
    } else {
      float pct = ((float)f_dip / (float)ac_target - 1.f) * 100.f;
      hint = diff < 0 ? T_SHORTEN : T_LENGTHEN;
      int32_t dk = (int32_t)((adiff + 500) / 1000);
      chsnprintf(detail, sizeof(detail), T_DIP_OFFSET_FMT,
                 pct < 0 ? -pct : pct, (int)dk, diff < 0 ? T_LOW : T_HIGH);
    }
  }
  scr_text_scaled(hint, PANEL_X, HINT_Y, 2, hc, SCR_BG);
  if (detail[0]) scr_text_wrap(detail, PANEL_X, HINT_Y + 2 * FONT_GET_HEIGHT + 6, PANEL_W - PANEL_X, SCR_DIM, SCR_BG);

  // no dip line on a flat curve, nor on a minimum that is only a sweep edge
  draw_chart(flat || dip_at_edge ? -1 : best_i);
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
  auto near = [&](int i) {
    int64_t w = (int64_t)ham_bands[i].stop - ham_bands[i].start;
    return mid >= ham_bands[i].start - w && mid <= ham_bands[i].stop + w;
  };
  // the current band first: CB sits inside the margin of 10m
  if (ac_band < ham_bands_count && near(ac_band)) return ac_band;
  for (int i = 0; i < ham_bands_count; i++)
    if (near(i)) return i;
  return ac_band;
}

const char *antenna_band_name(void) {
  return ham_bands[ac_band].name;
}

int64_t antenna_target(void) {
  if (ac_target) return ac_target;
  return ((int64_t)ham_bands[ac_band].start + ham_bands[ac_band].stop) / 2;
}

static bool ac_force;

int antenna_band(void) { return ac_band; }

void antenna_select(int band) {
  ac_band = band;
  ac_force = true;
}

void band_set_region(int r) {
  if (r < 1 || r > 3) r = 1;
  const char *name = ham_bands_count ? ham_bands[ac_band].name : "20m";
  region = r;
  build_bands();
  int b = 0;
  for (int i = 0; i < ham_bands_count; i++)
    if (!strcmp(ham_bands[i].name, name)) { b = i; break; }
  ac_band = b;
  ac_target = 0;
}

void antenna_enter(void) {
  int b = ac_force ? ac_band : band_of_sweep();
  ac_force = false;
  draw_frame();
  select_band(b);
}

void antenna_resume(void) {
  draw_frame();
  draw_bar();
  draw_values();
}

static void target_typed(int64_t f) {
  int n = points();
  int64_t f0 = f_at(0), f1 = f_at(n - 1);
  ac_target = f < f0 ? f0 : f > f1 ? f1 : f;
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
    ui_fullscreen_exit();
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
    if (y < SCR_BAR_H && x >= CAL_X - 8) {
      ui_open_calwiz(true);
      return;
    }
    int key = scr_key_at(x, y);
    if (key >= 0) {
      switch (key) {
      case 0: select_band(ac_band - 1); break;
      case 1: select_band(ac_band + 1); break;
      case 2: move_target(((int64_t)ham_bands[ac_band].start + ham_bands[ac_band].stop) / 2); break;
      default: ui_fullscreen_exit(); break;
      }
      return;
    }
    // a tap on the TARGET row: type the target
    if (x < PANEL_W && y >= ROW_Y0 + 4 * ROW_H - 6 && y < ROW_Y0 + 5 * ROW_H) {
      int n = points();
      keypad_open(T_TARGET_FREQUENCY, "MHz", 6, f_at(0), f_at(n - 1), ac_target, target_typed);
      return;
    }
    if (x >= CHART_X && x < CHART_X + CHART_W && y >= CHART_Y && y < CHART_Y + CHART_H) {
      int n = points();
      int64_t f0 = f_at(0), f1 = f_at(n - 1);
      move_target(f0 + (f1 - f0) * (x - CHART_X) / (CHART_W - 1));
    }
  }
}
