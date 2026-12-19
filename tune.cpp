/*
 * Tune Mode for the NanoVNA V2 Plus4: one frequency, measured live.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 *
 * Idea from NanoVNA-DipStick's Tune Mode (HamRadioDude); the code is our own.
 *
 * The sweep is set to START = STOP = the tune frequency, so every point of
 * a sweep measures the same frequency: their average gives a steady reading.
 *   top:     frequency and step;
 *   left:    SWR (large) and rating;
 *   right:   R + jX, |Z|, phase, return loss, Q, series L or C;
 *   bottom:  SWR meter with the best SWR seen since the last change;
 *   keys:    -, +, STEP, MENU. Jog: frequency; jog press: step.
 */
#include <math.h>
#include "common.hpp"
#include "globals.hpp"
#include "ili9341.hpp"
#include "Font.h"
#include "plot.hpp"
#include "ui.hpp"
#include "tune.hpp"
#include "antenna.hpp"
#include "screen.hpp"
#include "lang.hpp"
#include "keypad.hpp"
#include <mculib/printf.hpp>

using UIHW::UIEvent;

// ---- layout --------------------------------------------------------------
#define X0         8
#define METER_X    8
#define METER_W    (LCD_WIDTH - 2 * METER_X)
#if !SCR_SMALL
#define FREQ_Y     44
#define STEP_Y     (FREQ_Y + 12)  // step: right of the frequency
#define SWR_Y      104
#define SWR_SCALE  5
#define LABEL_DY   14             // label above a value
#define COL_X      250
#define VAL_X      356
#define ROW_Y0     98
#define ROW_H      22
#define METER_Y    236
#define METER_H    16
#define METER_LBL  18
#define TICK_DY    6
#else
#define FREQ_Y     32
#define STEP_Y     (FREQ_Y + 24)  // step: under the frequency, on the right
#define SWR_Y      84
#define SWR_SCALE  4
#define LABEL_DY   11
#define COL_X      150
#define VAL_X      222
#define ROW_Y0     72
#define ROW_H      13
#define METER_Y    166
#define METER_H    12
#define METER_LBL  13
#define TICK_DY    4
#endif
#define METER_MAX  5.0f

// ---- state ---------------------------------------------------------------
static const int32_t tn_steps[] = { 100, 1000, 10000, 100000, 1000000 };
static const char *const tn_step_names[] = { "100 Hz", "1 kHz", "10 kHz", "100 kHz", "1 MHz" };
#define TN_STEPS (int)(sizeof(tn_steps) / sizeof(tn_steps[0]))

static int64_t tn_freq;
static int8_t  tn_step = 1;
static uint8_t tn_skip;          // sweeps to ignore after a frequency change
static float   tn_best;          // best SWR since the last change

static const char *const row_labels[] = {
  "R + jX", T_MAGNITUDE, T_PHASE, T_RETURN_LOSS, "Q", T_SERIES,
};
#define ROWS (int)(sizeof(row_labels) / sizeof(row_labels[0]))

int64_t tune_frequency(void) { return tn_freq; }
int     tune_step(void)      { return tn_step; }

void tune_restore(int64_t freq, int step) {
  if (freq >= FREQUENCY_MIN && freq <= FREQUENCY_MAX) tn_freq = freq;
  if (step >= 0 && step < TN_STEPS) tn_step = step;
}

// ---- drawing -------------------------------------------------------------
static void draw_freq(void) {
  char buf[24];
  int32_t hz = (int32_t)(tn_freq % 1000000);
  chsnprintf(buf, sizeof(buf), "%d.%03d %03d", (int)(tn_freq / 1000000),
             (int)(hz / 1000), (int)(hz % 1000));
  ili9341_fill(X0, FREQ_Y, SCR_SMALL ? LCD_WIDTH - 2 * X0 : COL_X - X0 + 100, 3 * FONT_GET_HEIGHT, SCR_BG);
  int x = scr_text_scaled(buf, X0, FREQ_Y, 3, SCR_TEXT, SCR_BG);
  scr_text("MHz", x + 6, FREQ_Y + 3 * FONT_GET_HEIGHT - FONT_GET_HEIGHT, SCR_DIM, SCR_BG);
  chsnprintf(buf, sizeof(buf), T_STEP_FMT, tn_step_names[tn_step]);
  ili9341_fill(LCD_WIDTH - 120, STEP_Y, 112, FONT_STR_HEIGHT, SCR_BG);
  scr_text(buf, LCD_WIDTH - 8 - scr_text_width(buf, 1), STEP_Y, SCR_ACCENT, SCR_BG);
}

static void draw_row(int i, const char *value, uint16_t fg) {
  int y = ROW_Y0 + i * ROW_H;
  ili9341_fill(VAL_X, y, LCD_WIDTH - VAL_X, FONT_STR_HEIGHT, SCR_BG);
  scr_text(value, VAL_X, y, fg, SCR_BG);
}

static int meter_x(float s) {
  if (s < 1.f) s = 1.f;
  if (s > METER_MAX) s = METER_MAX;
  return METER_X + (int)((s - 1.f) * (METER_W - 1) / (METER_MAX - 1.f));
}

static void draw_meter(float s) {
  int xs = meter_x(s);
  // the best mark sticks out of the bar: clear above and below it
  ili9341_fill(METER_X - 2, METER_Y - 4, METER_W + 4, 4, SCR_BG);
  ili9341_fill(METER_X - 2, METER_Y + METER_H, METER_W + 4, 4, SCR_BG);
  ili9341_fill(METER_X, METER_Y, xs - METER_X + 1, METER_H, swr_color(s));
  ili9341_fill(xs + 1, METER_Y, METER_X + METER_W - xs - 1, METER_H, SCR_OFF);
  // best seen: a white mark across the bar
  if (tn_best < 50.f) {
    int xb = meter_x(tn_best);
    ili9341_fill(xb - 1, METER_Y - 4, 3, METER_H + 8, SCR_TEXT);
  }
}

static void draw_meter_frame(void) {
  static const float ticks[] = { 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f };
  static const char *const names[] = { "1", "1.5", "2", "3", "4", "5" };
  ili9341_fill(0, METER_Y - 6, LCD_WIDTH, METER_H + 30, SCR_BG);
  scr_text("SWR", METER_X, METER_Y - METER_LBL, SCR_DIM, SCR_BG);
  scr_text(T_BEST, LCD_WIDTH - 8 - scr_text_width(T_BEST "  ", 1) - 40, METER_Y - METER_LBL, SCR_DIM, SCR_BG);
  for (unsigned i = 0; i < sizeof(ticks) / sizeof(ticks[0]); i++) {
    int x = meter_x(ticks[i]);
    int w = scr_text_width(names[i], 1);
    int tx = x - w / 2;
    if (tx < 0) tx = 0;
    if (tx + w > LCD_WIDTH) tx = LCD_WIDTH - w;
    scr_text(names[i], tx, METER_Y + METER_H + TICK_DY, SCR_DIM, SCR_BG);
  }
  draw_meter(1.f);
}

static void draw_best(void) {
  char buf[12];
  int x = LCD_WIDTH - 8 - 40;
  ili9341_fill(x, METER_Y - METER_LBL, 40, FONT_STR_HEIGHT, SCR_BG);
  if (tn_best < 50.f) {
    fmt_swr(buf, sizeof(buf), tn_best);
    scr_text(buf, x, METER_Y - METER_LBL, SCR_TEXT, SCR_BG);
  }
}

static void draw_frame(void) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  scr_bar(T_TUNE_MODE_TITLE);
  scr_cal_label(LCD_WIDTH - 8);
  scr_text(T_FREQUENCY, X0, FREQ_Y - LABEL_DY, SCR_DIM, SCR_BG);
  scr_text(T_TAP_FREQ_TO_TYPE, LCD_WIDTH - 8 -
           scr_text_width(T_TAP_FREQ_TO_TYPE, 1), FREQ_Y - LABEL_DY, SCR_DIM, SCR_BG);
  scr_text("SWR", X0, SWR_Y - LABEL_DY, SCR_DIM, SCR_BG);
  for (int i = 0; i < ROWS; i++)
    scr_text(row_labels[i], COL_X, ROW_Y0 + i * ROW_H, SCR_DIM, SCR_BG);
  draw_meter_frame();
  scr_key(0, "-", false);
  scr_key(1, "+", false);
  scr_key(2, T_KEY_STEP, false);
  scr_key(3, T_KEY_MENU, true);
}

static void draw_waiting(void) {
  ili9341_fill(X0, SWR_Y, COL_X - X0 - 8, SWR_SCALE * FONT_GET_HEIGHT + 8 + SCR_RATE_SQ + 4, SCR_BG);
  scr_text(T_MEASURING, X0, SWR_Y + SWR_SCALE * FONT_GET_HEIGHT / 2, SCR_DIM, SCR_BG);
  for (int i = 0; i < ROWS; i++) draw_row(i, "", SCR_TEXT);
}

// ---- measurement ------------------------------------------------------------
static void set_freq(int64_t f) {
  if (f < FREQUENCY_MIN) f = FREQUENCY_MIN;
  if (f > FREQUENCY_MAX) f = FREQUENCY_MAX;
  tn_freq = f;
  ui_set_sweep_range(f, f);
  tn_skip = 1;        // the next completed sweep may still hold old points
  tn_best = 99.f;
  draw_freq();
  draw_best();
}

void tune_enter(void) {
  if (tn_freq == 0) tn_freq = antenna_target();
  draw_frame();
  set_freq(tn_freq);
  draw_waiting();
}

void tune_on_sweep(void) {
  if (tn_skip) { tn_skip--; return; }
  int n = sweep_points;
  complexf g = 0;
  for (int i = 0; i < n; i++) g += measured[0][i];
  g /= (float)n;

  float s = rf_swr(g);
  if (s < tn_best) tn_best = s;
  char buf[32];

  // SWR, large, and rating
  fmt_swr(buf, sizeof(buf), s);
  ili9341_fill(X0, SWR_Y, COL_X - X0 - 8, SWR_SCALE * FONT_GET_HEIGHT, SCR_BG);
  scr_text_scaled(buf, X0, SWR_Y, SWR_SCALE, swr_color(s), SCR_BG);
  scr_rating(X0, SWR_Y + SWR_SCALE * FONT_GET_HEIGHT + (SCR_SMALL ? 5 : 8), s);

  float r, x;
  rf_z(g, &r, &x);
  float ax = x < 0 ? -x : x;
  char sign = x < 0 ? '-' : '+';
  // mculib's printf ignores "%.0f": print large values as integers
  if (r > 9999.f || r < -9999.f || ax > 9999.f)
    chsnprintf(buf, sizeof(buf), T_OPEN_Q);
  else if (r < 100.f && ax < 100.f)
    chsnprintf(buf, sizeof(buf), "%.1f %cj%.1f " S_OHM, r, sign, ax);
  else
    chsnprintf(buf, sizeof(buf), "%d %cj%d " S_OHM, (int)r, sign, (int)ax);
  draw_row(0, buf, SCR_TEXT);

  float zm = sqrtf(r * r + x * x);
  if (zm > 9999.f) chsnprintf(buf, sizeof(buf), ">9999 " S_OHM);
  else if (zm < 100.f) chsnprintf(buf, sizeof(buf), "%.1f " S_OHM, zm);
  else chsnprintf(buf, sizeof(buf), "%d " S_OHM, (int)zm);
  draw_row(1, buf, SCR_TEXT);

  chsnprintf(buf, sizeof(buf), "%.1f deg", atan2f(x, r) * 57.29578f);
  draw_row(2, buf, SCR_TEXT);

  float gm = abs(g);
  if (gm < 0.001f) chsnprintf(buf, sizeof(buf), ">60 dB");
  else chsnprintf(buf, sizeof(buf), "%.1f dB", -20.f * log10f(gm));
  draw_row(3, buf, SCR_TEXT);

  if (r > 0.1f) chsnprintf(buf, sizeof(buf), "%.2f", ax / r);
  else chsnprintf(buf, sizeof(buf), "-");
  draw_row(4, buf, SCR_TEXT);

  // series reactance as an inductance or a capacitance at this frequency
  float w = 2.f * (float)M_PI * (float)tn_freq;
  if (ax < 0.5f) {
    chsnprintf(buf, sizeof(buf), T_RESONANT);
  } else if (x > 0) {
    float l = x / w;
    if (l < 1e-6f) chsnprintf(buf, sizeof(buf), "L %.1f nH", l * 1e9f);
    else           chsnprintf(buf, sizeof(buf), "L %.2f uH", l * 1e6f);
  } else {
    float c = 1.f / (w * ax);
    if (c < 1e-9f) chsnprintf(buf, sizeof(buf), "C %.1f pF", c * 1e12f);
    else           chsnprintf(buf, sizeof(buf), "C %.2f nF", c * 1e9f);
  }
  draw_row(5, buf, SCR_TEXT);

  draw_meter(s);
  draw_best();
  scr_cal_label(LCD_WIDTH - 8);
}

// ---- events -------------------------------------------------------------------
static void step_freq(int dir) {
  int64_t st = tn_steps[tn_step];
  // move to the next multiple of the step, so 14.0743 + 1 kHz gives 14.075
  int64_t f = (tn_freq / st) * st;
  if (dir > 0) f += st;
  else if (f == tn_freq) f -= st;
  set_freq(f);
  draw_waiting();
}

static void next_step(void) {
  tn_step = (tn_step + 1) % TN_STEPS;
  draw_freq();
}

static void tune_typed(int64_t f) { tn_freq = f; }   // tune_enter() sets it

void tune_process(UIEvent evt) {
  if (evt.isLeverLongPress()) { ui_fullscreen_exit(); return; }
  if (evt.isLeverClick())     { next_step(); return; }
  if (evt.isJog())            { step_freq(evt.isJogLeft() ? -1 : 1); return; }
  if (!evt.isTouchPress()) return;
  int x, y;
  if (!touch_position(&x, &y)) return;
  switch (scr_key_at(x, y)) {
  case 0: step_freq(-1); break;
  case 1: step_freq(1); break;
  case 2: next_step(); break;
  case 3: ui_fullscreen_exit(); break;
  default:
    if (y >= FREQ_Y - LABEL_DY && y < FREQ_Y + 3 * FONT_GET_HEIGHT + 4) {
      keypad_open(T_TUNE_FREQUENCY, "MHz", 6, FREQUENCY_MIN, FREQUENCY_MAX, tn_freq, tune_typed);
      break;
    }
    // a tap on the meter clears the best SWR seen
    if (y >= METER_Y - 20 && y < METER_Y + METER_H + 20) {
      tn_best = 99.f;
      draw_best();
    }
    break;
  }
}
