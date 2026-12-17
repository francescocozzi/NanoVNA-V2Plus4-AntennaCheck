/*
 * Guided calibration wizard for the NanoVNA V2 Plus4.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 *
 * Three pages, 480x320 landscape:
 *   intro:  range to calibrate (current sweep, HF + 6 m, all ham bands);
 *   steps:  OPEN, SHORT, LOAD on port 1, then THRU (optional), one page
 *           each, with a drawing of the ports and the standard to connect;
 *   done:   correction on, save to a slot.
 * The standards are measured with the firmware's own cal_collect(), the
 * same path as the CALIBRATE menu.
 */
#include <string.h>
#include "common.hpp"
#include "globals.hpp"
#include "ili9341.hpp"
#include "Font.h"
#include "plot.hpp"
#include "ui.hpp"
#include "calwiz.hpp"
#include "screen.hpp"
#include "lang.hpp"
#include <mculib/printf.hpp>

using UIHW::UIEvent;

enum { CW_INTRO, CW_STEP, CW_DONE };

#define CW_STEPS 4
static const uint8_t cw_types[CW_STEPS] = { CAL_OPEN, CAL_SHORT, CAL_LOAD, CAL_THRU };
static const char *const cw_names[CW_STEPS] = { "OPEN", "SHORT", "LOAD", "THRU" };
static const char *const cw_help[CW_STEPS] = {
  T_CONNECT_OPEN,
  T_CONNECT_SHORT,
  T_CONNECT_LOAD,
  T_CONNECT_THRU,
};

typedef struct { uint32_t start, stop; const char *name; } cw_range_t;
static const cw_range_t cw_ranges[] = {
  {       0,         0, T_CURRENT_SWEEP },
  { 1800000,  54000000, "HF + 6 m" },
  { 1800000, 450000000, T_ALL_HAM_BANDS },
};
#define CW_RANGES (int)(sizeof(cw_ranges) / sizeof(cw_ranges[0]))

static uint8_t cw_state;
static uint8_t cw_step;
static uint8_t cw_done_mask;      // bit i: standard i measured
static uint8_t cw_range;
static bool    cw_active;
static bool    cw_measuring;
static bool    cw_to_antenna;
static int8_t  cw_saved;          // slot saved to, -1 none, -2 failed
static int64_t cw_orig_start, cw_orig_stop;

// ---- layout --------------------------------------------------------------
#define X0        8
#define STRIP_W   ((LCD_WIDTH - 2 * X0) / CW_STEPS)
#if !SCR_SMALL
#define STRIP_Y   32
#define STRIP_H   22
#define BIG_Y     72
#define BIG_SCALE 4
#define SUB_Y     128
#define HELP_Y    166
#define STATUS_Y  240
#define ART_X     300
#define ART_Y     60
#define ART_W     170             // instrument body
#define ART_H     96
#define ART_TOP   50              // from ART_Y to the top of the body
#define PORT_W    36
#define PORT_H    18
#define PORT_IN   22              // port from the side of the body
#else
#define STRIP_Y   22
#define STRIP_H   16
#define BIG_Y     44
#define BIG_SCALE 3
#define SUB_Y     72
#define HELP_Y    94
#define STATUS_Y  194
#define ART_X     206
#define ART_Y     44
#define ART_W     108
#define ART_H     60
#define ART_TOP   36
#define PORT_W    26
#define PORT_H    12
#define PORT_IN   12
#endif


static void clear_body(void) {
  ili9341_fill(0, SCR_BAR_H, LCD_WIDTH, SCR_KEY_Y - SCR_BAR_H, SCR_BG);
}

static void draw_bar(const char *right) {
  scr_bar(T_CALWIZ_TITLE);
  if (right) scr_text(right, LCD_WIDTH - 8 - scr_text_width(right, 1), SCR_BAR_TY, SCR_TEXT, SCR_BAR);
}

static void draw_status(const char *s, uint16_t fg) {
  ili9341_fill(0, STATUS_Y, ART_X - 4, FONT_STR_HEIGHT + 2, SCR_BG);
  if (s) scr_text(s, X0, STATUS_Y, fg, SCR_BG);
}

static void draw_keys(const char *k0, const char *k1, const char *k2, const char *k3) {
  scr_key(0, k0, false);
  scr_key(1, k1, false);
  scr_key(2, k2, false);
  scr_key(3, k3, true);
}

// OPEN SHORT LOAD THRU boxes: green when measured, yellow for the current one.
static void draw_strip(void) {
  for (int i = 0; i < CW_STEPS; i++) {
    int x = X0 + i * STRIP_W;
    uint16_t bg = SCR_KEY, fg = SCR_DIM;
    if (cw_done_mask & (1 << i))                   { bg = SCR_GOOD;   fg = SCR_BG; }
    if (cw_state == CW_STEP && cw_step == i)       { bg = SCR_ACCENT; fg = SCR_BG; }
    ili9341_fill(x, STRIP_Y, STRIP_W - 4, STRIP_H, bg);
    const char *s = cw_names[i];
    scr_text(s, x + (STRIP_W - 4 - scr_text_width(s, 1)) / 2, STRIP_Y + (STRIP_H - FONT_GET_HEIGHT) / 2, fg, bg);
  }
}

static void range_text(char *buf, int len) {
  char a[12], b[12];
  fmt_mhz(a, sizeof(a), ui_get_sweep(ST_START));
  fmt_mhz(b, sizeof(b), ui_get_sweep(ST_STOP));
  chsnprintf(buf, len, "%s - %s MHz", a, b);
}

// Top edge of the instrument with its two ports. The ports in use are
// highlighted; an arrow points at port 1, or a cable joins the two for THRU.
static void draw_ports(int step) {
  const int body_y = ART_Y + ART_TOP, body_w = ART_W, body_h = ART_H;
  const int pw = PORT_W, ph = PORT_H;
  // Seen from the front, the Plus4 has CH0 (port 1) on the left; the V2_2
  // (S-A-A-2) has it on the right.
#if BOARD_REVISION <= 2
  const int p2 = ART_X + PORT_IN, p1 = ART_X + body_w - PORT_IN - pw;
#else
  const int p1 = ART_X + PORT_IN, p2 = ART_X + body_w - PORT_IN - pw;
#endif
  const int lh = SCR_LINE_H;
  ili9341_fill(ART_X - 4, ART_Y, LCD_WIDTH - ART_X + 4, body_y + body_h + 4 - ART_Y, SCR_BG);
  // body outline
  ili9341_fill(ART_X, body_y, body_w, 2, SCR_DIM);
  ili9341_fill(ART_X, body_y + body_h - 2, body_w, 2, SCR_DIM);
  ili9341_fill(ART_X, body_y, 2, body_h, SCR_DIM);
  ili9341_fill(ART_X + body_w - 2, body_y, 2, body_h, SCR_DIM);
  bool thru = (step == 3);
  uint16_t c1 = SCR_ACCENT, c2 = thru ? SCR_ACCENT : SCR_GRID;
  ili9341_fill(p1, body_y - ph, pw, ph, c1);
  ili9341_fill(p2, body_y - ph, pw, ph, c2);
  scr_text("PORT 1", p1 + (pw - scr_text_width("PORT 1", 1)) / 2, body_y + lh / 2, c1, SCR_BG);
  scr_text("PORT 2", p2 + (pw - scr_text_width("PORT 2", 1)) / 2, body_y + lh / 2, thru ? c2 : SCR_DIM, SCR_BG);
  scr_text("CH0", p1 + (pw - scr_text_width("CH0", 1)) / 2, body_y + lh * 3 / 2, SCR_DIM, SCR_BG);
  scr_text("CH1", p2 + (pw - scr_text_width("CH1", 1)) / 2, body_y + lh * 3 / 2, SCR_DIM, SCR_BG);
  int c1x = p1 + pw / 2, c2x = p2 + pw / 2;
  if (thru) {
    // cable from the top of port 1 to the top of port 2
    int cy = ART_Y + 6;
    ili9341_fill(c1x - 2, cy, 4, body_y - ph - cy, SCR_ACCENT);
    ili9341_fill(c2x - 2, cy, 4, body_y - ph - cy, SCR_ACCENT);
    int cl = c1x < c2x ? c1x : c2x;
    ili9341_fill(cl - 2, cy, (c1x > c2x ? c1x - c2x : c2x - c1x) + 4, 4, SCR_ACCENT);
  } else {
    // arrow pointing down at port 1
    const int ah = SCR_SMALL ? 9 : 14;    // arrow head
    int top = ART_Y + 2, head = body_y - ph - ah - 2;
    ili9341_fill(c1x - 2, top, 4, head - top, SCR_ACCENT);
    for (int r = 0; r < ah; r++)
      ili9341_fill(c1x - (ah - 1 - r), head + r, 2 * (ah - 1 - r) + 1, 1, SCR_ACCENT);
    const char *s = cw_names[step];
    // standard name beside the arrow, on the side towards the body centre
    int tx = (c1x < ART_X + body_w / 2) ? c1x + 12 : c1x - 12 - scr_text_width(s, 1);
    scr_text(s, tx, top + 4, SCR_ACCENT, SCR_BG);
  }
}

// ---- pages ---------------------------------------------------------------
static void draw_intro(void) {
  char buf[40];
  draw_bar(NULL);
  clear_body();
#if !SCR_SMALL
  const int y0 = 36, y1 = 54, y2 = 84;
#else
  const int y0 = 24, y1 = 36, y2 = 56;
#endif
  scr_text(T_RANGE_TO_CALIBRATE, X0, y0, SCR_DIM, SCR_BG);
  range_text(buf, sizeof(buf));
  scr_text_scaled(buf, X0, y1, 2, SCR_TEXT, SCR_BG);
  chsnprintf(buf, sizeof(buf), T_RANGE_POINTS_FMT, cw_ranges[cw_range].name, ui_sweep_points());
  scr_text(buf, X0, y2, SCR_ACCENT, SCR_BG);
  static const char *const lines[] = {
    T_CW_INTRO1,
    T_CW_INTRO2,
    T_CW_INTRO3,
    "",
    T_CW_INTRO4,
    T_CW_INTRO5,
    T_CW_INTRO6,
    T_CW_INTRO7,
  };
#if !SCR_SMALL
  for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
    scr_text(lines[i], X0, 112 + i * 20, SCR_TEXT, SCR_BG);
#else
  scr_para(lines, sizeof(lines) / sizeof(lines[0]), X0, 74, LCD_WIDTH - 2 * X0, SCR_TEXT, SCR_BG);
#endif
  draw_keys(T_KEY_CANCEL, T_KEY_RANGE, "", T_KEY_START);
}

static void draw_step(void) {
  char buf[16];
  chsnprintf(buf, sizeof(buf), T_STEP_OF_FMT, cw_step + 1, CW_STEPS);
  draw_bar(buf);
  clear_body();
  draw_strip();
  scr_text_scaled(cw_names[cw_step], X0, BIG_Y, BIG_SCALE, SCR_ACCENT, SCR_BG);
  scr_text_scaled(cw_step == 3 ? "PORT 1 - PORT 2" : T_ON_PORT1, X0, SUB_Y, 2, SCR_TEXT, SCR_BG);
#if !SCR_SMALL
  scr_text(cw_help[cw_step], X0, HELP_Y, SCR_TEXT, SCR_BG);
  if (cw_step == 3)
    scr_text(T_CW_SKIP_OK, X0, HELP_Y + 18, SCR_DIM, SCR_BG);
  scr_text(T_CW_THEN_MEASURE, X0, HELP_Y + 36, SCR_DIM, SCR_BG);
#else
  // a narrow column on the left of the drawing
  const int w = ART_X - X0 - 8;
  int y = scr_text_wrap(cw_help[cw_step], X0, HELP_Y, w, SCR_TEXT, SCR_BG) + 4;
  if (cw_step == 3)
    y = scr_text_wrap(T_CW_SKIP_OK, X0, y, w, SCR_DIM, SCR_BG) + 4;
  scr_text_wrap(T_CW_THEN_MEASURE, X0, y, w, SCR_DIM, SCR_BG);
#endif
  draw_ports(cw_step);
  draw_status(NULL, SCR_BG);
  draw_keys(T_KEY_CANCEL, cw_step > 0 ? S_LARROW " " T_KEY_BACK : "", cw_step == 3 ? T_KEY_SKIP : "", T_KEY_MEASURE);
}

static void draw_done(void) {
  char buf[64], r[40];
  draw_bar(NULL);
  clear_body();
  draw_strip();
  scr_text_scaled(T_DONE, X0, BIG_Y, BIG_SCALE, SCR_GOOD, SCR_BG);
  range_text(r, sizeof(r));
  chsnprintf(buf, sizeof(buf), T_CORRECTION_ON_FMT, r);
  const char *measured_s = (cw_done_mask & (1 << 3)) ? T_CW_ALL_MEASURED : T_CW_THRU_SKIPPED;
#if !SCR_SMALL
  scr_text(buf, X0, SUB_Y, SCR_TEXT, SCR_BG);
  scr_text(measured_s, X0, SUB_Y + 18, SCR_TEXT, SCR_BG);
  scr_text(T_CW_SAVE1, X0, SUB_Y + 46, SCR_DIM, SCR_BG);
  scr_text(T_CW_SAVE2, X0, SUB_Y + 64, SCR_DIM, SCR_BG);
#else
  const int w = LCD_WIDTH - 2 * X0;
  int y = scr_text_wrap(buf, X0, SUB_Y, w, SCR_TEXT, SCR_BG);
  y = scr_text_wrap(measured_s, X0, y, w, SCR_TEXT, SCR_BG) + SCR_LINE_H / 2;
  static const char *const save_lines[] = { T_CW_SAVE1, T_CW_SAVE2 };
  scr_para(save_lines, 2, X0, y, w, SCR_DIM, SCR_BG);
#endif
  if (cw_saved >= 0) {
    chsnprintf(buf, sizeof(buf), T_SAVED_TO_SLOT_FMT, cw_saved);
    draw_status(buf, SCR_GOOD);
    draw_keys("", "", "", T_KEY_EXIT);
  } else {
    draw_status(cw_saved == -2 ? T_SAVE_FAILED : NULL, SCR_BAD);
    draw_keys(T_KEY_EXIT, T_KEY_SAVE " 1", T_KEY_SAVE " 2", T_KEY_SAVE " 0");
  }
}

// ---- actions -------------------------------------------------------------
static void apply_range(void) {
  if (cw_range == 0) ui_set_sweep_range(cw_orig_start, cw_orig_stop);
  else ui_set_sweep_range(cw_ranges[cw_range].start, cw_ranges[cw_range].stop);
}

static void finish(void) {
  cw_active = false;
  ui_calwiz_exit(cw_to_antenna);
}

static void measure(void) {
  cw_measuring = true;
  draw_keys("", "", "", "");
  draw_status(T_CW_MEASURING, SCR_ACCENT);
  ui_cal_collect(cw_types[cw_step]);
}

static void go_done(void) {
  ui_cal_done();
  cw_state = CW_DONE;
  cw_saved = -1;
  draw_done();
}

static void save(int slot) {
  cw_saved = ui_caldata_save(slot) == 0 ? slot : -2;
  draw_done();
}

void calwiz_enter(bool to_antenna) {
  cw_active = true;
  cw_to_antenna = to_antenna;
  cw_state = CW_INTRO;
  cw_step = 0;
  cw_done_mask = 0;
  cw_measuring = false;
  cw_saved = -1;
  cw_orig_start = ui_get_sweep(ST_START);
  cw_orig_stop = ui_get_sweep(ST_STOP);
  // from Antenna Check one calibration for all bands is what is needed
  cw_range = to_antenna ? 2 : 0;
  apply_range();
  // the pages only redraw the body and the keys: clear the gaps once
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  draw_intro();
}

void calwiz_collected(void) {
  if (!cw_active || !cw_measuring) return;
  cw_measuring = false;
  cw_done_mask |= 1 << cw_step;
  if (cw_step < CW_STEPS - 1) {
    cw_step++;
    draw_step();
  } else {
    go_done();
  }
}

void calwiz_process(UIEvent evt) {
  if (cw_measuring) return;
  int key = -1;
  if (evt.isLeverClick()) {
    key = 3;                      // the jog press is the yellow key
  } else if (evt.isTouchPress()) {
    int x, y;
    if (!touch_position(&x, &y)) return;
    key = scr_key_at(x, y);
  }
  if (key < 0) return;

  switch (cw_state) {
  case CW_INTRO:
    if (key == 0) {
      cw_range = 0;
      apply_range();
      finish();
    } else if (key == 1) {
      cw_range = (cw_range + 1) % CW_RANGES;
      apply_range();
      draw_intro();
    } else if (key == 3) {
      ui_cal_reset();
      cw_state = CW_STEP;
      cw_step = 0;
      cw_done_mask = 0;
      draw_step();
    }
    break;
  case CW_STEP:
    if (key == 0) {
      ui_cal_abort();
      if (!cw_to_antenna) ui_set_sweep_range(cw_orig_start, cw_orig_stop);
      finish();
    } else if (key == 1 && cw_step > 0) {
      cw_step--;
      draw_step();
    } else if (key == 2 && cw_step == 3) {
      go_done();
    } else if (key == 3) {
      measure();
    }
    break;
  case CW_DONE:
    if (cw_saved >= 0) {
      if (key == 3) finish();
    } else if (key == 0) {
      finish();
    } else {
      save(key == 3 ? 0 : key);
    }
    break;
  }
}
