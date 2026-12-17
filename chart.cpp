/*
 * Charts for the NanoVNA V2 Plus4: SWR, Smith and R + jX across a band,
 * with a marker.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 *
 * Idea from NanoVNA-DipStick's charts (HamRadioDude); the code is our own.
 *
 * Left panel: marker frequency, SWR, impedance, return loss. Right: the
 * chart of the band (same sweep as Antenna Check: the band plus half its
 * width on each side). There is no frame buffer: the SWR and R + jX charts
 * are drawn one column at a time, the Smith chart a few rows at a time, with
 * the grid circles found row by row in integer arithmetic.
 */
#include <math.h>
#include "common.hpp"
#include "globals.hpp"
#include "ili9341.hpp"
#include "Font.h"
#include "plot.hpp"
#include "ui.hpp"
#include "chart.hpp"
#include "antenna.hpp"
#include "screen.hpp"
#include "lang.hpp"
#include <mculib/printf.hpp>

using UIHW::UIEvent;

enum { CH_SWR, CH_SMITH, CH_RX, CH_COUNT };
static const char *const ch_titles[CH_COUNT] = { T_SWR_CHART_TITLE, T_SMITH_CHART_TITLE, T_RX_CHART_TITLE };
static const char *const ch_names[CH_COUNT]  = { "SWR", "Smith", "R + jX" };

// ---- layout --------------------------------------------------------------
#define X0        8
#if !SCR_SMALL
#define AREA_X    196
#define AREA_Y    30
#define AREA_W    276
#define AREA_H    232
#define SM_R      114                          // Smith chart radius
#define PANEL_H   200
// left panel, from AREA_Y
#define P_FREQ    14
#define P_MHZ     25
#define P_SWRL    46
#define P_SWR     60
#define P_Z       104
#define P_RL      124
#define P_BAND    150
#define P_HELP    210
#else
#define AREA_X    136
#define AREA_Y    22
#define AREA_W    180
#define AREA_H    174
#define SM_R      85
#define PANEL_H   126
#define P_FREQ    11
#define P_MHZ     18
#define P_SWRL    34
#define P_SWR     44
#define P_Z       74
#define P_RL      88
#define P_BAND    106
#define P_HELP    150
#endif
#define SM_CX     (AREA_W / 2)                 // centre, relative to the area
#define SM_CY     (AREA_H / 2)
#define SWR_MAX   5.0f

#define C_SHADE   RGB565( 24,  20,   0)
#define C_LINE21  RGB565( 60, 170, 110)
#define C_TRACE   RGB565(255, 220,   0)
#define C_TRACE2  RGB565( 80, 200, 255)
#define C_AXIS    RGB565(110, 110, 110)

// ---- state ---------------------------------------------------------------
static int8_t  ch_type;
static int8_t  ch_band;
static int16_t ch_marker = -1;
static uint8_t ch_skip;
static bool    ch_valid;

const char *chart_name(void) { return ch_names[ch_type]; }
int  chart_type(void) { return ch_type; }
void chart_set_type(int t) { if (t >= 0 && t < CH_COUNT) ch_type = t; }

static int points(void) { return sweep_points; }

// ---- small helpers -----------------------------------------------------------
static int32_t isqrt(int32_t v) {
  if (v <= 0) return 0;
  uint32_t x = v, r = 0, b = 1u << 30;
  while (b > x) b >>= 2;
  while (b) {
    if (x >= r + b) { x -= r + b; r = (r >> 1) + b; }
    else r >>= 1;
    b >>= 2;
  }
  return r;
}

static int col_of_index(int i) {
  int n = points();
  return n > 1 ? i * (AREA_W - 1) / (n - 1) : 0;
}

static int index_of_col(int c) {
  int n = points();
  return (c * (n - 1) + (AREA_W - 1) / 2) / (AREA_W - 1);
}

static int best_index(void) {
  int n = points(), bi = 0;
  float b = rf_swr(measured[0][0]);
  for (int i = 1; i < n; i++) {
    float s = rf_swr(measured[0][i]);
    if (s < b) { b = s; bi = i; }
  }
  return bi;
}

// ---- left panel ----------------------------------------------------------------
static void draw_panel(void) {
  char buf[32], f[16];
  int w = AREA_X - (SCR_SMALL ? 4 : 8);
  ili9341_fill(0, AREA_Y, w, PANEL_H, SCR_BG);
  scr_text(T_MARKER, X0, AREA_Y, SCR_DIM, SCR_BG);
  if (!ch_valid) {
    scr_text(T_MEASURING, X0, AREA_Y + P_SWRL / 2, SCR_DIM, SCR_BG);
    return;
  }
  complexf g = measured[0][ch_marker];
  int64_t hz = ui_frequency_at(ch_marker);
  int32_t khz = (int32_t)((hz + 50) / 100);   // 100 Hz resolution
  chsnprintf(f, sizeof(f), "%d.%04d", (int)(khz / 10000), (int)(khz % 10000));
  int x = scr_text_scaled(f, X0, AREA_Y + P_FREQ, 2, SCR_TEXT, SCR_BG);
  scr_text("MHz", x + (SCR_SMALL ? 2 : 4), AREA_Y + P_MHZ, SCR_DIM, SCR_BG);

  float s = rf_swr(g);
  scr_text("SWR", X0, AREA_Y + P_SWRL, SCR_DIM, SCR_BG);
  fmt_swr(buf, sizeof(buf), s);
  scr_text_scaled(buf, X0, AREA_Y + P_SWR, 3, swr_color(s), SCR_BG);

  float r, xr;
  rf_z(g, &r, &xr);
  float ax = xr < 0 ? -xr : xr;
  char sign = xr < 0 ? '-' : '+';
  if (r > 9999.f || r < -9999.f || ax > 9999.f) chsnprintf(buf, sizeof(buf), "Z " T_OPEN_Q);
  else if (r < 100.f && ax < 100.f) chsnprintf(buf, sizeof(buf), "Z %.1f %cj%.1f " S_OHM, r, sign, ax);
  else chsnprintf(buf, sizeof(buf), "Z %d %cj%d " S_OHM, (int)r, sign, (int)ax);
  scr_text(buf, X0, AREA_Y + P_Z, SCR_TEXT, SCR_BG);

  float gm = abs(g);
  if (gm < 0.001f) chsnprintf(buf, sizeof(buf), "RL >60 dB");
  else chsnprintf(buf, sizeof(buf), "RL %.1f dB", -20.f * log10f(gm));
  scr_text(buf, X0, AREA_Y + P_RL, SCR_TEXT, SCR_BG);

  const ham_band_t *b = &ham_bands[ch_band];
  fmt_mhz(buf, sizeof(buf), b->start);
  fmt_mhz(f, sizeof(f), b->stop);
  char line[40];
  chsnprintf(line, sizeof(line), "%s  %s-%s", b->name, buf, f);
  if (scr_text_width(line, 1) <= w - X0) {
    scr_text(line, X0, AREA_Y + P_BAND, SCR_ACCENT, SCR_BG);
  } else {
    // a long name or GHz edges: name, then the edges on the next line
    scr_text(b->name, X0, AREA_Y + P_BAND, SCR_ACCENT, SCR_BG);
    chsnprintf(line, sizeof(line), "%s-%s", buf, f);
    scr_text(line, X0, AREA_Y + P_BAND + FONT_STR_HEIGHT + 2, SCR_ACCENT, SCR_BG);
  }
}

// ---- SWR and R + jX: one column at a time -------------------------------------
static int swr_y(float s) {
  if (s > SWR_MAX) s = SWR_MAX;
  if (s < 1.f) s = 1.f;
  return AREA_H - 1 - (int)((s - 1.f) * (AREA_H - 1) / (SWR_MAX - 1.f));
}

// Top of the label of grid line v (2..5); the top one stays inside the chart.
static int swr_label_y(int v) {
  int y = swr_y((float)v) - FONT_GET_HEIGHT / 2;
  return y < 1 ? 1 : y;
}

static float rx_scale = 200;

static int rx_y(float v) {
  int y = AREA_H / 2 - (int)(v * (AREA_H / 2 - 2) / rx_scale);
  if (y < 0) y = 0;
  if (y > AREA_H - 1) y = AREA_H - 1;
  return y;
}

static void choose_rx_scale(void) {
  static const float steps[] = { 25, 50, 100, 200, 500, 1000, 2000, 5000 };
  float m = 0;
  for (int i = 0; i < points(); i++) {
    float r, x;
    rf_z(measured[0][i], &r, &x);
    if (r < 0) r = -r;
    if (x < 0) x = -x;
    if (r > m) m = r;
    if (x > m) m = x;
  }
  rx_scale = steps[sizeof(steps) / sizeof(steps[0]) - 1];
  for (unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); i++)
    if (m * 1.05f <= steps[i]) { rx_scale = steps[i]; break; }
}

static void put_segment(uint16_t *buf, int ya, int yb, uint16_t c) {
  if (ya > yb) { int t = ya; ya = yb; yb = t; }
  for (int k = ya; k <= yb + 1 && k < AREA_H; k++) buf[k] = c;
}

static void draw_columns(void) {
  const ham_band_t *b = &ham_bands[ch_band];
  int n = points();
  int64_t f0 = ui_frequency_at(0), f1 = ui_frequency_at(n - 1);
  auto col_of = [&](int64_t f) -> int {
    if (f1 == f0) return 0;
    return (int)((f - f0) * (AREA_W - 1) / (f1 - f0));
  };
  int c_lo = col_of(b->start), c_hi = col_of(b->stop);
  int c_m = ch_valid ? col_of_index(ch_marker) : -1;
  bool rx = (ch_type == CH_RX);
  if (rx && ch_valid) choose_rx_scale();
  int g1, g2, g3;
  if (rx) { g1 = rx_y(0); g2 = rx_y(50); g3 = rx_y(-50); }
  else    { g1 = swr_y(2.f); g2 = swr_y(3.f); g3 = swr_y(4.f); }
  int prev1 = -1, prev2 = -1;

  for (int c = 0; c < AREA_W; c++) {
    uint16_t *buf = ili9341_spi_buffer;
    bool in_band = c >= c_lo && c <= c_hi;
    uint16_t bg = in_band ? C_SHADE : SCR_BG;
    for (int y = 0; y < AREA_H; y++) buf[y] = bg;
    if (rx) {
      if ((c & 3) == 0) buf[g1] = C_AXIS;          // zero
      if ((c & 7) < 4) { buf[g2] = C_LINE21; buf[g3] = C_LINE21; }  // +-50 ohm
    } else {
      if ((c & 7) < 4) buf[g1] = C_LINE21;          // 2:1
      if ((c & 3) == 0) { buf[g2] = SCR_GRID; buf[g3] = SCR_GRID; }
    }
    if (c == 0 || c == AREA_W - 1)
      for (int y = 0; y < AREA_H; y++) buf[y] = SCR_GRID;
    buf[0] = SCR_GRID; buf[AREA_H - 1] = SCR_GRID;
    if (c == c_lo || c == c_hi)
      for (int y = 0; y < AREA_H; y++) buf[y] = SCR_ACCENT;
    if (c == c_m)
      for (int y = 0; y < AREA_H; y++) buf[y] = SCR_TEXT;
    if (ch_valid) {
      float pos = (float)c * (n - 1) / (AREA_W - 1);
      int i = (int)pos;
      float t = pos - i;
      complexf g = (i >= n - 1) ? measured[0][n - 1]
                                : measured[0][i] * (1 - t) + measured[0][i + 1] * t;
      if (rx) {
        float r, x;
        rf_z(g, &r, &x);
        int y1 = rx_y(r), y2 = rx_y(x);
        put_segment(buf, prev1 < 0 ? y1 : prev1, y1, C_TRACE);
        put_segment(buf, prev2 < 0 ? y2 : prev2, y2, C_TRACE2);
        prev1 = y1; prev2 = y2;
      } else {
        int y = swr_y(rf_swr(g));
        if (y > AREA_H - 3) y = AREA_H - 3;
        put_segment(buf, prev1 < 0 ? y : prev1, y, C_TRACE);
        prev1 = y;
      }
    }
    ili9341_bulk(AREA_X + c, AREA_Y, 1, AREA_H);
  }
}

// ---- Smith chart: a few rows at a time -------------------------------------------
typedef struct { int16_t x, y, r; uint16_t color; bool clip; } circle_t;
static circle_t sm_circles[14];
static int sm_ncircles;
static int16_t sm_px[SWEEP_POINTS_MAX], sm_py[SWEEP_POINTS_MAX];

static void smith_setup(void) {
  static const float vals[] = { 0.2f, 0.5f, 1.f, 2.f, 5.f };
  int k = 0;
  sm_circles[k++] = { SM_CX, SM_CY, SM_R, C_AXIS, false };         // |gamma| = 1
  sm_circles[k++] = { SM_CX, SM_CY, SM_R / 3, C_LINE21, false };   // SWR 2:1
  for (float v : vals) {
    // constant resistance: centre (v/(v+1), 0), radius 1/(v+1)
    sm_circles[k++] = { (int16_t)(SM_CX + SM_R * v / (v + 1)), SM_CY,
                        (int16_t)(SM_R / (v + 1)), SCR_GRID, false };
  }
  static const float xvals[] = { 0.5f, 1.f, 2.f };
  for (float v : xvals) {
    // constant reactance +-v: centre (1, +-1/v), radius 1/v, inside |gamma| <= 1
    int16_t r = (int16_t)(SM_R / v);
    sm_circles[k++] = { SM_CX + SM_R, (int16_t)(SM_CY - r), r, SCR_GRID, true };
    sm_circles[k++] = { SM_CX + SM_R, (int16_t)(SM_CY + r), r, SCR_GRID, true };
  }
  sm_ncircles = k;
}

static inline void span(uint16_t *row, int a, int b, int lo, int hi, uint16_t c) {
  if (a < lo) a = lo;
  if (b > hi) b = hi;
  for (int x = a; x <= b; x++) row[x] = c;
}

static void smith_points(void) {
  int n = points();
  for (int i = 0; i < n; i++) {
    complexf g = measured[0][i];
    float m = abs(g);
    if (m > 1.f) g /= m;
    sm_px[i] = (int16_t)(SM_CX + g.real() * SM_R);
    sm_py[i] = (int16_t)(SM_CY - g.imag() * SM_R);
  }
}

static void draw_smith(void) {
  // as many rows as fit in the SPI buffer (4 rows of 276 pixels do not)
  const int STRIP = SPI_BUFFER_SIZE / AREA_W;
  static_assert(SPI_BUFFER_SIZE / AREA_W >= 1, "chart wider than the SPI buffer");
  int n = points();
  if (ch_valid) smith_points();
  int mx = ch_valid ? sm_px[ch_marker] : -100, my = ch_valid ? sm_py[ch_marker] : -100;
  for (int y0 = 0; y0 < AREA_H; y0 += STRIP) {
    int h = (AREA_H - y0) < STRIP ? (AREA_H - y0) : STRIP;
    uint16_t *buf = ili9341_spi_buffer;
    for (int i = 0; i < AREA_W * h; i++) buf[i] = SCR_BG;
    for (int dy = 0; dy < h; dy++) {
      int y = y0 + dy;
      uint16_t *row = buf + dy * AREA_W;
      // inside of the unit circle on this row
      int du = y - SM_CY;
      int ux = isqrt(SM_R * SM_R - du * du);
      if (SM_R * SM_R - du * du < 0) ux = -1;
      if (y == SM_CY) span(row, SM_CX - SM_R, SM_CX + SM_R, 0, AREA_W - 1, C_AXIS);
      for (int k = 0; k < sm_ncircles; k++) {
        const circle_t *c = &sm_circles[k];
        int d = y - c->y;
        int32_t r2 = (int32_t)c->r * c->r, d2 = (int32_t)d * d;
        int32_t outer = r2 + c->r - d2;
        if (outer < 0) continue;
        int xo = isqrt(outer);
        int32_t inner = r2 - c->r - d2;
        int xi = inner > 0 ? isqrt(inner) : 0;
        int lo = 0, hi = AREA_W - 1;
        if (c->clip) {
          if (ux < 0) continue;
          lo = SM_CX - ux; hi = SM_CX + ux;
        }
        span(row, c->x - xo, c->x - xi, lo, hi, c->color);
        span(row, c->x + xi, c->x + xo, lo, hi, c->color);
      }
    }
    // trace: every segment that crosses this strip, two pixels wide
    if (ch_valid) {
      for (int i = 1; i < n; i++) {
        int xa = sm_px[i - 1], ya = sm_py[i - 1], xb = sm_px[i], yb = sm_py[i];
        int ymin = ya < yb ? ya : yb, ymax = ya < yb ? yb : ya;
        if (ymax + 1 < y0 || ymin > y0 + h - 1) continue;
        int dx = xb - xa, dy = yb - ya;
        int steps = (dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy) ? (dx < 0 ? -dx : dx) : (dy < 0 ? -dy : dy);
        if (steps == 0) steps = 1;
        for (int s = 0; s <= steps; s++) {
          int x = xa + dx * s / steps, y = ya + dy * s / steps;
          for (int oy = 0; oy < 2; oy++) {
            int ry = y + oy - y0;
            if (ry < 0 || ry >= h) continue;
            for (int ox = 0; ox < 2; ox++) {
              int rx = x + ox;
              if (rx >= 0 && rx < AREA_W) buf[ry * AREA_W + rx] = C_TRACE;
            }
          }
        }
      }
      // marker: a white square outline, 9 x 9
      for (int dy = 0; dy < h; dy++) {
        int ry = y0 + dy - my;
        if (ry < -4 || ry > 4) continue;
        uint16_t *row = buf + dy * AREA_W;
        if (ry == -4 || ry == 4) span(row, mx - 4, mx + 4, 0, AREA_W - 1, SCR_TEXT);
        else {
          if (mx - 4 >= 0) row[mx - 4] = SCR_TEXT;
          if (mx + 4 < AREA_W) row[mx + 4] = SCR_TEXT;
        }
      }
    }
    ili9341_bulk(AREA_X, AREA_Y + y0, AREA_W, h);
  }
}

// ---- whole page ---------------------------------------------------------------
static void draw_scale(void) {
  char buf[24];
  int y = AREA_Y + AREA_H + 3;
#if !SCR_SMALL
  ili9341_fill(AREA_X - 24, AREA_Y, 22, AREA_H, SCR_BG);
#else
  // only where the labels go: the left panel reaches this far on other rows
  for (int v = 2; v <= 5; v++)
    ili9341_fill(AREA_X - 20, AREA_Y + swr_label_y(v), 19, FONT_STR_HEIGHT, SCR_BG);
  ili9341_fill(AREA_X - 20, AREA_Y + rx_y(0) - FONT_GET_HEIGHT / 2, 19, FONT_STR_HEIGHT, SCR_BG);
#endif
  ili9341_fill(AREA_X, y, AREA_W, FONT_STR_HEIGHT, SCR_BG);
  if (ch_type == CH_SMITH) {
    // names of the two ends of the axis, and the 2:1 circle
    const int ty = AREA_Y + SM_CY - FONT_GET_HEIGHT - 2;
    scr_text(T_SM_SHORT, AREA_X + SM_CX - SM_R + 3, ty, SCR_DIM, SCR_BG);
    scr_text(T_OPEN_LC, AREA_X + SM_CX + SM_R - 3 - scr_text_width(T_OPEN_LC, 1), ty, SCR_DIM, SCR_BG);
    // below the axis, so that it does not run into "open"
    scr_text("2:1", AREA_X + SM_CX + SM_R / 3 + 3, AREA_Y + SM_CY + 3, C_LINE21, SCR_BG);
    return;
  }
  int n = points();
  fmt_mhz(buf, sizeof(buf), ui_frequency_at(0));
  scr_text(buf, AREA_X, y, SCR_DIM, SCR_BG);
  fmt_mhz(buf, sizeof(buf), ui_frequency_at(n - 1));
  scr_text(buf, AREA_X + AREA_W - scr_text_width(buf, 1), y, SCR_DIM, SCR_BG);
  if (ch_type == CH_SWR) {
    scr_text("MHz", AREA_X + (AREA_W - scr_text_width("MHz", 1)) / 2, y, SCR_DIM, SCR_BG);
    // SWR values of the grid lines, right-aligned to the chart
    static const char *const lab[] = { "2:1", "3", "4", "5" };
    for (int v = 2; v <= 5; v++) {
      const char *t = lab[v - 2];
      scr_text(t, AREA_X - 3 - scr_text_width(t, 1), AREA_Y + swr_label_y(v), v == 2 ? C_LINE21 : SCR_DIM, SCR_BG);
    }
  } else {
    chsnprintf(buf, sizeof(buf), "R  X  %d " S_OHM, (int)rx_scale);
    int x = AREA_X + (AREA_W - scr_text_width(buf, 1)) / 2;
    scr_text("R", x, y, C_TRACE, SCR_BG);
    scr_text("X", x + scr_text_width("R  ", 1), y, C_TRACE2, SCR_BG);
    chsnprintf(buf, sizeof(buf), "+-%d " S_OHM, (int)rx_scale);
    scr_text(buf, x + scr_text_width("R  X  ", 1), y, SCR_DIM, SCR_BG);
    scr_text("0", AREA_X - 12, AREA_Y + rx_y(0) - FONT_GET_HEIGHT / 2, C_AXIS, SCR_BG);
  }
}

static void draw_chart(void) {
  if (ch_type == CH_SMITH) draw_smith();
  else draw_columns();
  draw_scale();
}

static void draw_bar(void) {
  scr_bar(ch_titles[ch_type]);
  scr_cal_label(LCD_WIDTH - 8);
}

static void draw_frame(void) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  draw_bar();
  int y = scr_text_wrap(T_JOG_MARKER, X0, AREA_Y + P_HELP, AREA_X - X0 - 4, SCR_DIM, SCR_BG);
  scr_text_wrap(T_PRESS_NEXT_CHART, X0, SCR_SMALL ? y : AREA_Y + 226, AREA_X - X0 - 4, SCR_DIM, SCR_BG);
  scr_key(0, S_LARROW " " T_KEY_BAND, false);
  scr_key(1, T_KEY_BAND " " S_RARROW, false);
  scr_key(2, T_KEY_CHART, true);
  scr_key(3, T_KEY_MENU, false);
}

static void select_band(int b) {
  if (b < 0) b = ham_bands_count - 1;
  if (b >= ham_bands_count) b = 0;
  ch_band = b;
  antenna_select(b);
  const ham_band_t *hb = &ham_bands[b];
  int64_t w = hb->stop - hb->start;
  int64_t lo = hb->start - w / 2, hi = hb->stop + w / 2;
  if (lo < FREQUENCY_MIN) lo = FREQUENCY_MIN;
  ui_set_sweep_range(lo, hi);
  ch_valid = false;
  ch_marker = -1;
  ch_skip = 1;        // the next completed sweep may still hold old points
  draw_bar();
  draw_panel();
  draw_chart();
}

void chart_enter(void) {
  if (ch_type == CH_SMITH) smith_setup();
  draw_frame();
  select_band(antenna_band());
}

void chart_on_sweep(void) {
  if (ch_skip) { ch_skip--; return; }
  ch_valid = true;
  if (ch_marker < 0 || ch_marker >= points()) ch_marker = best_index();
  draw_panel();
  draw_chart();
  scr_cal_label(LCD_WIDTH - 8);
}

static void move_marker(int i) {
  if (!ch_valid) return;
  int n = points();
  if (i < 0) i = 0;
  if (i > n - 1) i = n - 1;
  ch_marker = i;
  draw_panel();
  draw_chart();
}

static void next_chart(void) {
  ch_type = (ch_type + 1) % CH_COUNT;
  if (ch_type == CH_SMITH) smith_setup();
  draw_bar();
  draw_chart();
}

void chart_process(UIEvent evt) {
  if (evt.isLeverLongPress()) { ui_fullscreen_exit(); return; }
  if (evt.isLeverClick())     { next_chart(); return; }
  if (evt.isJog()) {
    int step = evt.isTick() ? 5 : 1;
    move_marker(ch_marker + (evt.isJogLeft() ? -step : step));
    return;
  }
  if (!evt.isTouchPress()) return;
  int x, y;
  if (!touch_position(&x, &y)) return;
  switch (scr_key_at(x, y)) {
  case 0: select_band(ch_band - 1); return;
  case 1: select_band(ch_band + 1); return;
  case 2: next_chart(); return;
  case 3: ui_fullscreen_exit(); return;
  }
  if (!ch_valid || x < AREA_X || x >= AREA_X + AREA_W || y < AREA_Y || y >= AREA_Y + AREA_H)
    return;
  int cx = x - AREA_X, cy = y - AREA_Y;
  if (ch_type != CH_SMITH) {
    move_marker(index_of_col(cx));
    return;
  }
  // Smith: the point of the trace nearest to the tap
  int n = points(), bi = 0;
  int32_t bd = 0x7fffffff;
  for (int i = 0; i < n; i++) {
    int32_t dx = sm_px[i] - cx, dy = sm_py[i] - cy;
    int32_t d = dx * dx + dy * dy;
    if (d < bd) { bd = d; bi = i; }
  }
  move_marker(bi);
}
