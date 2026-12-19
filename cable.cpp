/*
 * Cable Check and Coax Test for the NanoVNA V2 Plus4.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 *
 * Idea from NanoVNA-DipStick's Cable Check and Coax Test (HamRadioDude);
 * the code is our own.
 *
 * A cable with its far end open or shorted reflects everything back, so
 * at its input gamma = +-1 * exp(-2 alpha l) * exp(-j 2 beta l):
 *   - the phase turns linearly with frequency; its slope is the round-trip
 *     delay, and the delay times the velocity factor times c is the length;
 *   - the phase extrapolated to 0 Hz is 0 for an open end, 180 deg for a short;
 *   - the size is the loss there and back: the one-way loss is half the
 *     return loss.
 * Coax Test uses the input impedances with the far end open and shorted:
 * Z0 = sqrt(Zopen * Zshort) at every frequency, whatever the length or the
 * velocity factor. Points where tan(beta l) is far from 1 are left out: one
 * of the two impedances is then huge or tiny and the product is mostly noise.
 */
#include <math.h>
#include "common.hpp"
#include "globals.hpp"
#include "ili9341.hpp"
#include "Font.h"
#include "plot.hpp"
#include "ui.hpp"
#include "cable.hpp"
#include "antenna.hpp"
#include "calwiz.hpp"
#include "screen.hpp"
#include "lang.hpp"
#include "keypad.hpp"
#include <mculib/printf.hpp>

using UIHW::UIEvent;

#define C_MPS        299792458.f
#define LEN_LO       2000000          // length sweep, Hz: inside every calibration range
#define LEN_HI       52000000
#define LONG_HI      12000000         // for cables too long for LEN_HI (about 100 m and more)
#define X0           8
#define TEXT_W       (LCD_WIDTH - 2 * X0)
#if !SCR_SMALL
#define LABEL_Y      (SCR_BAR_H + 8)
#define BIG_Y        48
#define BIG_SCALE    5
#define STATUS_DY    4               // status, right of the length
#define HINT_DY      40
#define MSG_DY       50              // message under a scale 3 heading
#define ROW_Y0       150
#define ROW_H        22
#define ROW_TY       4
#define VAL_X        210
#define SAVED_Y      (ROW_Y0 + 5 * ROW_H + 6)
#else
#define LABEL_Y      (SCR_BAR_H + 5)
#define BIG_Y        36
#define BIG_SCALE    4
#define STATUS_DY    2
#define HINT_DY      31
#define MSG_DY       28
#define ROW_Y0       86
#define ROW_H        16
#define ROW_TY       4
#define VAL_X        124
#define SAVED_Y      192
#endif

// ---- coax types (velocity factor in thousandths) ---------------------------
typedef struct { const char *name; uint16_t vf; } coax_t;
static coax_t coaxes[] = {
  { "RG-58",      660 }, { "RG-213",     660 }, { "RG-8X",      780 },
  { "RG-174",     660 }, { "RG-178",     695 }, { "RG-316",     695 },
  { "H155",       790 },
  { "Aircell 7",  830 }, { "Ecoflex 10", 860 }, { "Ecoflex 15", 860 },
  { "H2000 Flex", 830 }, { "LMR-400",    850 }, { "Custom",     660 },
};
#define COAXES  (int)(sizeof(coaxes) / sizeof(coaxes[0]))
#define CUSTOM  (COAXES - 1)
static int8_t cc_coax;

const char *cable_coax_name(void) { return coaxes[cc_coax].name; }
int  cable_coax(void) { return cc_coax; }
void cable_set_coax(int c) { if (c >= 0 && c < COAXES) cc_coax = c; }
int  cable_custom_vf(void) { return coaxes[CUSTOM].vf; }
void cable_set_custom_vf(int v) { if (v >= 300 && v <= 1000) coaxes[CUSTOM].vf = v; }
static float vf(void) { return coaxes[cc_coax].vf / 1000.f; }

// ---- analysis of the current sweep --------------------------------------------
typedef struct {
  float delay_ns;      // one way
  float mag;           // mean |gamma|
  bool  shorted;       // phase at 0 Hz near 180 deg
  bool  aliased;       // the phase turns too fast between points
  bool  valid;
} line_t;

static void analyze(line_t *L) {
  int n = sweep_points;
  float sx = 0, sy = 0, sxx = 0, sxy = 0, msum = 0, maxstep = 0;
  float prev = 0, acc = 0;
  for (int i = 0; i < n; i++) {
    complexf g = measured[0][i];
    float ph = atan2f(g.imag(), g.real());
    if (i > 0) {
      float d = ph - prev;
      while (d > (float)M_PI)   d -= 2 * (float)M_PI;
      while (d <= -(float)M_PI) d += 2 * (float)M_PI;
      acc += d;
      if (fabsf(d) > maxstep) maxstep = fabsf(d);
    } else acc = ph;
    prev = ph;
    float x = ui_frequency_at(i) * 1e-6f;           // MHz
    sx += x; sy += acc; sxx += x * x; sxy += x * acc;
    msum += abs(g);
  }
  float den = n * sxx - sx * sx;
  L->valid = n >= 3 && den > 0;
  if (!L->valid) return;
  float b = (n * sxy - sx * sy) / den;              // rad per MHz
  float a = (sy - b * sx) / n;                      // phase at 0 Hz
  while (a > (float)M_PI)   a -= 2 * (float)M_PI;
  while (a <= -(float)M_PI) a += 2 * (float)M_PI;
  // round trip: -b / (2 pi) microseconds; one way in ns: -b * 1000 / (4 pi)
  L->delay_ns = -b * 1000.f / (4 * (float)M_PI);
  if (L->delay_ns < 0) L->delay_ns = 0;
  L->mag = msum / n;
  L->shorted = fabsf(a) > (float)M_PI / 2;
  L->aliased = maxstep > 0.75f * (float)M_PI;
}

// Two readings of the same line agree: same far end, delay within 0.1 ns or 3%.
static bool agree(const line_t *a, const line_t *b) {
  if (!a->valid || !b->valid || a->shorted != b->shorted || a->aliased != b->aliased) return false;
  float d = fabsf(a->delay_ns - b->delay_ns), m = 0.03f * a->delay_ns;
  return d <= (m > 0.1f ? m : 0.1f);
}
#define MAX_TRIES 8

static float length_m(const line_t *L, float v) { return L->delay_ns * 1e-9f * v * C_MPS; }

// one-way loss of the current sweep, dB
static float sweep_loss(void) {
  float m = 0;
  for (int i = 0; i < sweep_points; i++) m += abs(measured[0][i]);
  m /= sweep_points;
  if (m >= 1.f) return 0;
  if (m < 1e-4f) m = 1e-4f;
  return -10.f * log10f(m);         // half of -20 log10
}

static void fmt_len(char *buf, int len, float m) {
  if (m < 100.f) chsnprintf(buf, len, "%.2f", m);
  else chsnprintf(buf, len, "%.1f", m);
}

static void row(int i, const char *label, const char *value, uint16_t fg) {
  int y = ROW_Y0 + i * ROW_H;
  ili9341_fill(0, y, LCD_WIDTH, ROW_H - 1, SCR_BG);
  ili9341_fill(X0, y + ROW_H - 1, LCD_WIDTH - 2 * X0, 1, SCR_EDGE);
  scr_text(label, X0, y + ROW_TY, SCR_DIM, SCR_BG);
  scr_text(value, VAL_X, y + ROW_TY, fg, SCR_BG);
}

// =============================================================================
// Cable Check
// =============================================================================
enum { CC_IDLE, CC_LEN, CC_LEN_LONG, CC_LOSS, CC_TABLE };
static uint8_t cc_phase;
static uint8_t cc_skip;
static bool    cc_table_view;
static line_t  cc_line, cc_prev;
static uint8_t cc_tries;
static bool    cc_have_line, cc_long;
static float   cc_loss;
static int8_t  cc_loss_band = -1;
static bool    cc_loss_nocal;
static float   tbl_loss[16];
static uint8_t tbl_state[16];
// The table has the ham bands of the region, not the other services.
static int tbl_count(void) { return ham_bands_ham < 16 ? ham_bands_ham : 16; }          // 0 none, 1 done, 2 done without calibration
static int8_t  tbl_i = -1;

static void start_sweep(int64_t lo, int64_t hi, uint8_t phase) {
  ui_set_sweep_range(lo, hi);
  cc_phase = phase;
  cc_skip = 1;              // the next completed sweep may still hold old points
  cc_tries = 0;
  cc_prev.valid = false;
}

static void cc_draw_big(void) {
  char buf[24];
  ili9341_fill(0, SCR_BAR_H, LCD_WIDTH, ROW_Y0 - SCR_BAR_H - 2, SCR_BG);
  scr_text(T_LENGTH, X0, LABEL_Y, SCR_DIM, SCR_BG);
  if (!cc_have_line) {
    scr_text(cc_phase == CC_IDLE ? T_PRESS_MEASURE : T_MEASURING, X0, BIG_Y + BIG_SCALE * 4, SCR_DIM, SCR_BG);
    return;
  }
  const line_t *L = &cc_line;
  bool loaded = L->mag < 0.3f;
  fmt_len(buf, sizeof(buf), length_m(L, vf()));
  uint16_t c = (loaded || L->aliased) ? SCR_WARN : SCR_TEXT;
  int x = scr_text_scaled(buf, X0, BIG_Y, BIG_SCALE, c, SCR_BG);
  scr_text_scaled("m", x + 6, BIG_Y + BIG_SCALE * FONT_GET_HEIGHT - 2 * FONT_GET_HEIGHT, 2, SCR_DIM, SCR_BG);
  const char *st; uint16_t sc;
  if (L->aliased)    { st = T_TOO_LONG;     sc = SCR_BAD; }
  else if (loaded)   { st = T_LOADED_END;   sc = SCR_WARN; }
  else if (L->shorted) { st = T_SHORTED_END; sc = SCR_ACCENT; }
  else               { st = T_OPEN_END;     sc = SCR_GOOD; }
  scr_text_scaled(st, LCD_WIDTH - 8 - scr_text_width(st, 2), BIG_Y + STATUS_DY, 2, sc, SCR_BG);
  const char *hint = L->aliased ? T_OVER_500M :
                     loaded ? T_FAR_END_ABSORBS :
                     L->shorted ? T_SHORT_AT_FAR_END : "";
  scr_text(hint, LCD_WIDTH - 8 - scr_text_width(hint, 1), BIG_Y + HINT_DY, SCR_DIM, SCR_BG);
}

static void cc_draw_rows(void) {
  char buf[40], a[16];
  chsnprintf(buf, sizeof(buf), "%s  VF %d.%02d", coaxes[cc_coax].name,
             coaxes[cc_coax].vf / 1000, (coaxes[cc_coax].vf % 1000 + 5) / 10);
  row(0, T_COAX, buf, SCR_ACCENT);
  if (cc_have_line) chsnprintf(buf, sizeof(buf), "%.1f ns", cc_line.delay_ns);
  else chsnprintf(buf, sizeof(buf), "-");
  row(1, T_DELAY_ONE_WAY, buf, SCR_TEXT);
  if (cc_have_line) chsnprintf(buf, sizeof(buf), "%s", cc_line.mag < 0.3f ? T_LOADED_Q :
                                                       cc_line.shorted ? T_SHORTED : T_OPEN_LC);
  else chsnprintf(buf, sizeof(buf), "-");
  row(2, T_FAR_END, buf, SCR_TEXT);
  int b = antenna_band();
  chsnprintf(a, sizeof(a), T_LOSS_ON_FMT, ham_bands[b].name);
  bool ok = cc_loss_band == b && cc_have_line && cc_line.mag >= 0.3f;
  if (ok && cc_loss < 0.05f) chsnprintf(buf, sizeof(buf), T_LOSS_TOO_SMALL);
  else if (ok) chsnprintf(buf, sizeof(buf), "%.2f dB%s", cc_loss, cc_loss_nocal ? "  (" T_NO_CAL_SHORT ")" : "");
  else chsnprintf(buf, sizeof(buf), cc_phase == CC_LOSS ? T_MEASURING : "-");
  row(3, a, buf, ok && cc_loss_nocal ? SCR_WARN : SCR_ACCENT);
  float m = cc_have_line ? length_m(&cc_line, vf()) : 0;
  if (ok && m >= 1.f && cc_loss >= 0.05f) chsnprintf(buf, sizeof(buf), "%.2f dB", cc_loss * 100.f / m);
  else chsnprintf(buf, sizeof(buf), "-");
  row(4, T_LOSS_PER_100M, buf, SCR_TEXT);
  ili9341_fill(0, ROW_Y0 + 5 * ROW_H, LCD_WIDTH, SCR_KEY_Y - ROW_Y0 - 5 * ROW_H, SCR_BG);
  scr_text_wrap(T_CABLE_HINT, X0, ROW_Y0 + 5 * ROW_H + 2, TEXT_W, SCR_DIM, SCR_BG);
}

// ---- loss table ----------------------------------------------------------------
#define TBL_ROWS   8              // 16 cells: the most ham bands of a region
#define TBL_H      ((SCR_KEY_Y - SCR_BAR_H - 4) / TBL_ROWS)
#define TBL_W      (LCD_WIDTH / 2)
#if !SCR_SMALL
#define TBL_VAL_X  100
#define TBL_TY     4
#define TBL_LINE2  15
#else
#define TBL_VAL_X  68
#define TBL_TY     3
#define TBL_LINE2  11
#endif

static void tbl_draw_cell(int i) {
  char buf[32];
  int col = i / TBL_ROWS, r = i % TBL_ROWS;
  int x = col * TBL_W, y = SCR_BAR_H + 4 + r * TBL_H;
  ili9341_fill(x, y, TBL_W, TBL_H - 1, SCR_BG);
  ili9341_fill(x + X0, y + TBL_H - 1, TBL_W - 2 * X0, 1, SCR_EDGE);
  scr_text_scaled(ham_bands[i].name, x + X0, y + (TBL_H - 2 * FONT_GET_HEIGHT) / 2, 2, SCR_TEXT, SCR_BG);
  int ty = y + TBL_TY;
  if (i == tbl_i && tbl_state[i] == 0) {
    scr_text(T_MEASURING, x + TBL_VAL_X, ty, SCR_ACCENT, SCR_BG);
    return;
  }
  if (tbl_state[i] == 0) return;
  bool tiny = tbl_loss[i] < 0.05f;
  if (tiny) chsnprintf(buf, sizeof(buf), "< 0.05 dB");
  else chsnprintf(buf, sizeof(buf), "%.2f dB", tbl_loss[i]);
  scr_text(buf, x + TBL_VAL_X, ty, tbl_state[i] == 2 ? SCR_WARN : SCR_ACCENT, SCR_BG);
  float m = cc_have_line ? length_m(&cc_line, vf()) : 0;
  if (tbl_state[i] == 2) chsnprintf(buf, sizeof(buf), T_NO_CAL_SHORT);
  else if (m >= 1.f && !tiny) chsnprintf(buf, sizeof(buf), "%.1f /100 m", tbl_loss[i] * 100.f / m);
  else buf[0] = 0;
  scr_text(buf, x + TBL_VAL_X, ty + TBL_LINE2, SCR_DIM, SCR_BG);
}

static void tbl_start_band(int i) {
  tbl_i = i;
  start_sweep(ham_bands[i].start, ham_bands[i].stop, CC_TABLE);
  tbl_draw_cell(i);
}

// ---- page ----------------------------------------------------------------------
static void cc_keys(void) {
  scr_key(0, T_COAX, false);
  scr_key(1, cc_table_view ? T_KEY_CABLE : T_KEY_TABLE, false);
  scr_key(2, cc_table_view ? T_KEY_AGAIN : T_KEY_MEASURE, true);
  scr_key(3, T_KEY_MENU, false);
}

static void cc_draw_all(void) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  scr_bar(cc_table_view ? T_CABLE_LOSS_TITLE : T_CABLE_CHECK_TITLE);
  scr_cal_label(LCD_WIDTH - 8);
  if (cc_table_view) {
    for (int i = 0; i < tbl_count(); i++) tbl_draw_cell(i);
  } else {
    cc_draw_big();
    cc_draw_rows();
  }
  cc_keys();
}

static void cc_measure(void) {
  cc_have_line = false;
  cc_long = false;
  cc_loss_band = -1;
  start_sweep(LEN_LO, LEN_HI, CC_LEN);
  cc_draw_big();
  cc_draw_rows();
}

static void cc_measure_loss(void) {
  const ham_band_t *b = &ham_bands[antenna_band()];
  start_sweep(b->start, b->stop, CC_LOSS);
  cc_draw_rows();
}

static void tbl_measure(void) {
  for (int i = 0; i < tbl_count(); i++) tbl_state[i] = 0;
  cc_draw_all();
  tbl_start_band(0);
}

void cable_enter(void) {
  cc_table_view = false;
  cc_draw_all();
  cc_measure();
}

void cable_on_sweep(void) {
  if (cc_phase == CC_IDLE) return;
  if (cc_skip) { cc_skip--; return; }
  switch (cc_phase) {
  case CC_LEN:
  case CC_LEN_LONG:
    analyze(&cc_line);
    // accept a reading only when the sweep before it gave the same
    if (!agree(&cc_line, &cc_prev) && ++cc_tries < MAX_TRIES) {
      cc_prev = cc_line;
      return;
    }
    if (cc_phase == CC_LEN && cc_line.valid && cc_line.aliased) {
      cc_long = true;
      start_sweep(LEN_LO, LONG_HI, CC_LEN_LONG);
      return;
    }
    cc_have_line = cc_line.valid;
    cc_draw_big();
    cc_measure_loss();
    break;
  case CC_LOSS:
    cc_loss = sweep_loss();
    cc_loss_band = antenna_band();
    cc_loss_nocal = ui_cal_state() != 1;
    cc_phase = CC_IDLE;
    cc_draw_rows();
    scr_cal_label(LCD_WIDTH - 8);
    break;
  case CC_TABLE:
    tbl_loss[tbl_i] = sweep_loss();
    tbl_state[tbl_i] = ui_cal_state() == 1 ? 1 : 2;
    tbl_draw_cell(tbl_i);
    if (tbl_i + 1 < tbl_count()) tbl_start_band(tbl_i + 1);
    else { cc_phase = CC_IDLE; tbl_i = -1; }
    break;
  }
}

static void cc_next_coax(void) {
  cc_coax = (cc_coax + 1) % COAXES;
  if (cc_table_view) {
    for (int i = 0; i < tbl_count(); i++) if (tbl_state[i]) tbl_draw_cell(i);
  } else {
    cc_draw_big();
    cc_draw_rows();
  }
}

void cable_process(UIEvent evt) {
  if (evt.isLeverLongPress()) { ui_fullscreen_exit(); return; }
  if (evt.isLeverClick()) {
    if (cc_table_view) tbl_measure(); else cc_measure();
    return;
  }
  if (evt.isJog()) {
    if (cc_table_view) return;
    int b = antenna_band() + (evt.isJogLeft() ? -1 : 1);
    if (b < 0) b = ham_bands_count - 1;
    if (b >= ham_bands_count) b = 0;
    antenna_select(b);
    if (cc_have_line && cc_phase != CC_LEN && cc_phase != CC_LEN_LONG) cc_measure_loss();
    else cc_draw_rows();
    return;
  }
  if (!evt.isTouchPress()) return;
  int x, y;
  if (!touch_position(&x, &y)) return;
  switch (scr_key_at(x, y)) {
  case 0: cc_next_coax(); break;
  case 1:
    cc_table_view = !cc_table_view;
    if (cc_table_view) tbl_measure();
    else { cc_phase = CC_IDLE; cc_draw_all(); if (cc_have_line) cc_measure_loss(); else cc_measure(); }
    break;
  case 2: if (cc_table_view) tbl_measure(); else cc_measure(); break;
  case 3: ui_fullscreen_exit(); break;
  }
}

// =============================================================================
// Coax Test
// =============================================================================
enum { CT_OPEN, CT_OPEN_RUN, CT_SHORT, CT_SHORT_RUN, CT_RESULT };
static uint8_t ct_state;
static uint8_t ct_skip;
static int16_t ct_open[SWEEP_POINTS_MAX][2];   // open-end gamma x 32000
static int     ct_n;
static line_t  ct_open_line, ct_short_line, ct_prev;
static uint8_t ct_tries;
static float   ct_z0;
static int     ct_points;
static int32_t ct_len_cm;                      // your length; 0 = not set
static int8_t  ct_step = 1;
static const int32_t ct_steps[] = { 1, 10, 100, 1000 };
static const char *const ct_step_names[] = { "0.01 m", "0.1 m", "1 m", "10 m" };
static float   ct_vf;

int  coax_length_cm(void) { return ct_len_cm; }
void coax_set_length_cm(int cm) { if (cm >= 0 && cm <= 65535) ct_len_cm = cm; }

static float ct_delay(void) {
  // both sweeps see the same line: average them when both read cleanly
  bool o = ct_open_line.valid && !ct_open_line.aliased;
  bool s = ct_short_line.valid && !ct_short_line.aliased;
  if (o && s) return (ct_open_line.delay_ns + ct_short_line.delay_ns) / 2;
  if (o) return ct_open_line.delay_ns;
  if (s) return ct_short_line.delay_ns;
  return 0;
}

static void ct_compute_vf(void) {
  float d = ct_delay();
  ct_vf = (ct_len_cm > 0 && d > 0.2f) ? (ct_len_cm / 100.f) / (d * 1e-9f * C_MPS) : 0;
}

static void ct_draw_len_row(int i) {
  char buf[40], l[16];
  if (ct_len_cm > 0) {
    fmt_len(l, sizeof(l), ct_len_cm / 100.f);
    chsnprintf(buf, sizeof(buf), T_LEN_STEP_FMT, l, ct_step_names[ct_step]);
  } else chsnprintf(buf, sizeof(buf), T_LEN_NOT_SET_FMT, ct_step_names[ct_step]);
  row(i, T_LENGTH_YOURS, buf, ct_len_cm > 0 ? SCR_TEXT : SCR_DIM);
}

static void ct_draw_body(void) {
  char buf[40];
  ili9341_fill(0, SCR_BAR_H, LCD_WIDTH, SCR_KEY_Y - SCR_BAR_H, SCR_BG);
  if (ct_state != CT_RESULT) {
    bool open = ct_state == CT_OPEN || ct_state == CT_OPEN_RUN;
    bool run = ct_state == CT_OPEN_RUN || ct_state == CT_SHORT_RUN;
    scr_text(open ? T_STEP_1_OF_2 : T_STEP_2_OF_2, X0, LABEL_Y, SCR_DIM, SCR_BG);
    scr_text_scaled(open ? T_FAR_END_OPEN : T_FAR_END_SHORTED, X0, BIG_Y, 3,
                    SCR_ACCENT, SCR_BG);
    int y = scr_text_wrap(open ? T_CT_CONNECT_OPEN : T_CT_SHORT_END,
                          X0, BIG_Y + MSG_DY, TEXT_W, SCR_TEXT, SCR_BG);
    if (!SCR_SMALL) y = BIG_Y + 70;
    scr_text_wrap(run ? T_CT_MEASURING : T_THEN_PRESS_MEASURE,
                  X0, y, TEXT_W, run ? SCR_ACCENT : SCR_TEXT, SCR_BG);
    ct_draw_len_row(1);
    scr_text_wrap(T_CT_LEN_HINT, X0, ROW_Y0 + 2 * ROW_H + 4, TEXT_W, SCR_DIM, SCR_BG);
    return;
  }
  scr_text(T_IMPEDANCE_Z0, X0, LABEL_Y, SCR_DIM, SCR_BG);
  if (ct_points < 3) {
    scr_text_scaled(T_NO_READING, X0, BIG_Y, 3, SCR_BAD, SCR_BG);
    scr_text_wrap(ct_points < 0 ? T_CT_SAME_TWICE : T_CT_TOO_SHORT,
                  X0, BIG_Y + MSG_DY, TEXT_W, SCR_TEXT, SCR_BG);
  } else {
    chsnprintf(buf, sizeof(buf), "%.1f", ct_z0);
    int x = scr_text_scaled(buf, X0, BIG_Y, BIG_SCALE, SCR_TEXT, SCR_BG);
    scr_text_scaled(S_OHM, x + 6, BIG_Y + BIG_SCALE * FONT_GET_HEIGHT - 2 * FONT_GET_HEIGHT, 2, SCR_DIM, SCR_BG);
    chsnprintf(buf, sizeof(buf), T_FROM_POINTS_FMT, ct_points);
    scr_text(buf, LCD_WIDTH - 8 - scr_text_width(buf, 1), BIG_Y + STATUS_DY, SCR_DIM, SCR_BG);
  }
  if (ct_vf > 0) chsnprintf(buf, sizeof(buf), "%.3f", ct_vf);
  else chsnprintf(buf, sizeof(buf), ct_len_cm > 0 ? "-" : T_SET_YOUR_LENGTH);
  row(0, T_VELOCITY_FACTOR, buf, ct_vf > 0 ? SCR_ACCENT : SCR_DIM);
  ct_draw_len_row(1);
  float d = ct_delay();
  if (d > 0) chsnprintf(buf, sizeof(buf), "%.1f ns", d);
  else chsnprintf(buf, sizeof(buf), "-");
  row(2, T_DELAY_ONE_WAY, buf, SCR_TEXT);
  if (d > 0) chsnprintf(buf, sizeof(buf), "%.2f m", d * 1e-9f * C_MPS);
  else chsnprintf(buf, sizeof(buf), "-");
  row(3, T_ELECTRICAL_LENGTH, buf, SCR_TEXT);
  scr_text_wrap(T_CT_USE_VF_HINT, X0, ROW_Y0 + 4 * ROW_H + 6, TEXT_W, SCR_DIM, SCR_BG);
}

static void ct_keys(void) {
  if (ct_state == CT_RESULT) {
    scr_key(0, ct_vf > 0 ? T_KEY_USE_VF : "", false);
    scr_key(1, "", false);
    scr_key(2, T_KEY_AGAIN, true);
  } else {
    scr_key(0, ct_state >= CT_SHORT ? T_KEY_BACK : "", false);
    scr_key(1, "", false);
    scr_key(2, T_KEY_MEASURE, true);
  }
  scr_key(3, T_KEY_MENU, false);
}

static void ct_draw_all(void) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  scr_bar(T_COAX_TEST_TITLE);
  scr_cal_label(LCD_WIDTH - 8);
  ct_draw_body();
  ct_keys();
}

static void ct_set_state(uint8_t s) {
  ct_state = s;
  ct_draw_body();
  ct_keys();
}

void coax_resume(void) {
  if (ct_state == CT_RESULT) ct_compute_vf();
  ct_draw_all();
}

static void len_typed(int64_t cm) { ct_len_cm = (int32_t)cm; }

void coax_enter(void) {
  ui_set_sweep_range(LEN_LO, LEN_HI);
  ct_state = CT_OPEN;
  ct_draw_all();
}

static void ct_measure(void) {
  ui_set_sweep_range(LEN_LO, LEN_HI);
  ct_skip = 1;
  ct_tries = 0;
  ct_prev.valid = false;
  ct_set_state(ct_state == CT_SHORT ? CT_SHORT_RUN : CT_OPEN_RUN);
}

static void ct_result(void) {
  analyze(&ct_short_line);
  // a test that saw the same far end twice has no meaning
  if (ct_open_line.valid && ct_short_line.valid && ct_open_line.shorted == ct_short_line.shorted) {
    ct_points = -1;
    ct_compute_vf();
    ct_set_state(CT_RESULT);
    return;
  }
  static float z0s[SWEEP_POINTS_MAX];
  int k = 0;
  int n = sweep_points < ct_n ? sweep_points : ct_n;
  for (int i = 0; i < n; i++) {
    complexf go(ct_open[i][0] / 32000.f, ct_open[i][1] / 32000.f);
    complexf gs = measured[0][i];
    float ro, xo, rs, xs;
    rf_z(go, &ro, &xo);
    rf_z(gs, &rs, &xs);
    float ao = sqrtf(ro * ro + xo * xo), as = sqrtf(rs * rs + xs * xs);
    if (!(as > 0.01f) || !(ao < 1e6f)) continue;
    float r = ao / as;
    if (r < 0.25f || r > 4.f) continue;
    z0s[k++] = sqrtf(ao * as);
  }
  ct_points = k;
  if (k >= 3) {
    // median: robust against the points next to a resonance
    for (int i = 1; i < k; i++) {
      float v = z0s[i];
      int j = i - 1;
      while (j >= 0 && z0s[j] > v) { z0s[j + 1] = z0s[j]; j--; }
      z0s[j + 1] = v;
    }
    ct_z0 = (k & 1) ? z0s[k / 2] : (z0s[k / 2 - 1] + z0s[k / 2]) / 2;
  }
  ct_compute_vf();
  ct_set_state(CT_RESULT);
}

void coax_on_sweep(void) {
  if (ct_state != CT_OPEN_RUN && ct_state != CT_SHORT_RUN) return;
  if (ct_skip) { ct_skip--; return; }
  line_t now;
  analyze(&now);
  if (!agree(&now, &ct_prev) && ++ct_tries < MAX_TRIES) {
    ct_prev = now;
    return;
  }
  if (ct_state == CT_OPEN_RUN) {
    ct_n = sweep_points;
    for (int i = 0; i < ct_n; i++) {
      complexf g = measured[0][i];
      float re = g.real(), im = g.imag();
      if (re > 1.02f) re = 1.02f;
      if (re < -1.02f) re = -1.02f;
      if (im > 1.02f) im = 1.02f;
      if (im < -1.02f) im = -1.02f;
      ct_open[i][0] = (int16_t)(re * 32000.f);
      ct_open[i][1] = (int16_t)(im * 32000.f);
    }
    ct_open_line = now;
    ct_set_state(CT_SHORT);
  } else {
    ct_result();
  }
  scr_cal_label(LCD_WIDTH - 8);
}

static void ct_change_len(int dir) {
  ct_len_cm += dir * ct_steps[ct_step];
  if (ct_len_cm < 0) ct_len_cm = 0;
  if (ct_len_cm > 65535) ct_len_cm = 65535;     // what the configuration keeps
  if (ct_state == CT_RESULT) {
    ct_compute_vf();
    ct_draw_body();
    ct_keys();
  } else ct_draw_len_row(1);
}

void coax_process(UIEvent evt) {
  if (evt.isLeverLongPress()) { ui_fullscreen_exit(); return; }
  if (evt.isLeverClick()) {
    ct_step = (ct_step + 1) % (int)(sizeof(ct_steps) / sizeof(ct_steps[0]));
    ct_draw_len_row(1);
    return;
  }
  if (evt.isJog()) { ct_change_len(evt.isJogLeft() ? -1 : 1); return; }
  if (!evt.isTouchPress()) return;
  int x, y;
  if (!touch_position(&x, &y)) return;
  // a tap on the LENGTH (YOURS) row: type it (not while measuring)
  if (scr_key_at(x, y) < 0 && y >= ROW_Y0 + ROW_H && y < ROW_Y0 + 2 * ROW_H &&
      ct_state != CT_OPEN_RUN && ct_state != CT_SHORT_RUN) {
    keypad_open(T_YOUR_CABLE_LENGTH, "m", 2, 1, 65535, ct_len_cm, len_typed);
    return;
  }
  switch (scr_key_at(x, y)) {
  case 0:
    if (ct_state == CT_RESULT && ct_vf > 0) {
      int v = (int)(ct_vf * 1000.f + 0.5f);
      if (v < 300) v = 300;
      if (v > 1000) v = 1000;
      coaxes[CUSTOM].vf = (uint16_t)v;
      cc_coax = CUSTOM;
      scr_text(T_SAVED_AS_CUSTOM, X0, SAVED_Y, SCR_GOOD, SCR_BG);
    } else if (ct_state == CT_SHORT) {
      ct_set_state(CT_OPEN);
    }
    break;
  case 2:
    if (ct_state == CT_RESULT) ct_set_state(CT_OPEN);
    else if (ct_state == CT_OPEN || ct_state == CT_SHORT) ct_measure();
    break;
  case 3: ui_fullscreen_exit(); break;
  }
}
