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
#include <mculib/printf.hpp>

using UIHW::UIEvent;

enum { CW_INTRO, CW_STEP, CW_DONE };

#define CW_STEPS 4
static const uint8_t cw_types[CW_STEPS] = { CAL_OPEN, CAL_SHORT, CAL_LOAD, CAL_THRU };
static const char *const cw_names[CW_STEPS] = { "OPEN", "SHORT", "LOAD", "THRU" };
static const char *const cw_help[CW_STEPS] = {
  "Connect the OPEN standard to PORT 1.",
  "Connect the SHORT standard to PORT 1.",
  "Connect the 50 ohm LOAD to PORT 1.",
  "Connect PORT 1 to PORT 2 with a cable.",
};

typedef struct { uint32_t start, stop; const char *name; } cw_range_t;
static const cw_range_t cw_ranges[] = {
  {       0,         0, "CURRENT SWEEP" },
  { 1800000,  54000000, "HF + 6 m" },
  { 1800000, 450000000, "ALL HAM BANDS" },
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
#define STRIP_Y   32
#define STRIP_H   22
#define BIG_Y     72
#define SUB_Y     128
#define HELP_Y    166
#define STATUS_Y  240
#define ART_X     300
#define ART_Y     60

// "14.175" (kHz resolution)
static void fmt_mhz(char *buf, int len, int64_t hz) {
  int32_t khz = (int32_t)((hz + 500) / 1000);
  chsnprintf(buf, len, "%d.%03d", (int)(khz / 1000), (int)(khz % 1000));
}

static void clear_body(void) {
  ili9341_fill(0, SCR_BAR_H, LCD_WIDTH, SCR_KEY_Y - SCR_BAR_H, SCR_BG);
}

static void draw_bar(const char *right) {
  scr_bar("CALIBRATION WIZARD");
  if (right) scr_text(right, LCD_WIDTH - 8 - scr_text_width(right, 1), 7, SCR_TEXT, SCR_BAR);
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
    int x = X0 + i * 116;
    uint16_t bg = SCR_KEY, fg = SCR_DIM;
    if (cw_done_mask & (1 << i))                   { bg = SCR_GOOD;   fg = SCR_BG; }
    if (cw_state == CW_STEP && cw_step == i)       { bg = SCR_ACCENT; fg = SCR_BG; }
    ili9341_fill(x, STRIP_Y, 112, STRIP_H, bg);
    const char *s = cw_names[i];
    scr_text(s, x + (112 - scr_text_width(s, 1)) / 2, STRIP_Y + (STRIP_H - FONT_GET_HEIGHT) / 2, fg, bg);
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
  const int body_y = ART_Y + 50, body_w = 170, body_h = 96;
  const int pw = 36, ph = 18;
  const int p1 = ART_X + 22, p2 = ART_X + body_w - 22 - pw;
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
  scr_text("PORT 1", p1 + (pw - scr_text_width("PORT 1", 1)) / 2, body_y + 8, c1, SCR_BG);
  scr_text("PORT 2", p2 + (pw - scr_text_width("PORT 2", 1)) / 2, body_y + 8, thru ? c2 : SCR_DIM, SCR_BG);
  scr_text("CH0", p1 + (pw - scr_text_width("CH0", 1)) / 2, body_y + 24, SCR_DIM, SCR_BG);
  scr_text("CH1", p2 + (pw - scr_text_width("CH1", 1)) / 2, body_y + 24, SCR_DIM, SCR_BG);
  int c1x = p1 + pw / 2, c2x = p2 + pw / 2;
  if (thru) {
    // cable from the top of port 1 to the top of port 2
    int cy = ART_Y + 6;
    ili9341_fill(c1x - 2, cy, 4, body_y - ph - cy, SCR_ACCENT);
    ili9341_fill(c2x - 2, cy, 4, body_y - ph - cy, SCR_ACCENT);
    ili9341_fill(c1x - 2, cy, c2x - c1x + 4, 4, SCR_ACCENT);
  } else {
    // arrow pointing down at port 1
    int top = ART_Y + 2, head = body_y - ph - 16;
    ili9341_fill(c1x - 2, top, 4, head - top, SCR_ACCENT);
    for (int r = 0; r < 14; r++)
      ili9341_fill(c1x - (13 - r), head + r, 2 * (13 - r) + 1, 1, SCR_ACCENT);
    const char *s = cw_names[step];
    scr_text(s, c1x + 12, top + 4, SCR_ACCENT, SCR_BG);
  }
}

// ---- pages ---------------------------------------------------------------
static void draw_intro(void) {
  char buf[40];
  draw_bar(NULL);
  clear_body();
  scr_text("RANGE TO CALIBRATE", X0, 36, SCR_DIM, SCR_BG);
  range_text(buf, sizeof(buf));
  scr_text_scaled(buf, X0, 54, 2, SCR_TEXT, SCR_BG);
  chsnprintf(buf, sizeof(buf), "%s, %d points", cw_ranges[cw_range].name, ui_sweep_points());
  scr_text(buf, X0, 84, SCR_ACCENT, SCR_BG);
  static const char *const lines[] = {
    "You will measure OPEN, SHORT and LOAD on PORT 1, then THRU",
    "between PORT 1 and PORT 2. THRU is optional: antennas only",
    "need PORT 1.",
    "",
    "Starting clears the calibration in use. CANCEL during the",
    "steps reloads the one saved in slot 0.",
    "RANGE: HF + 6 m or ALL HAM BANDS let Antenna Check reuse one",
    "calibration on every band.",
  };
  for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
    scr_text(lines[i], X0, 112 + i * 20, SCR_TEXT, SCR_BG);
  draw_keys("CANCEL", "RANGE", "", "START");
}

static void draw_step(void) {
  char buf[16];
  chsnprintf(buf, sizeof(buf), "STEP %d OF %d", cw_step + 1, CW_STEPS);
  draw_bar(buf);
  clear_body();
  draw_strip();
  scr_text_scaled(cw_names[cw_step], X0, BIG_Y, 4, SCR_ACCENT, SCR_BG);
  scr_text_scaled(cw_step == 3 ? "PORT 1 - PORT 2" : "on PORT 1", X0, SUB_Y, 2, SCR_TEXT, SCR_BG);
  scr_text(cw_help[cw_step], X0, HELP_Y, SCR_TEXT, SCR_BG);
  if (cw_step == 3)
    scr_text("Antennas only need PORT 1: SKIP is fine.", X0, HELP_Y + 18, SCR_DIM, SCR_BG);
  scr_text("Then tap MEASURE or press the jog.", X0, HELP_Y + 36, SCR_DIM, SCR_BG);
  draw_ports(cw_step);
  draw_status(NULL, SCR_BG);
  draw_keys("CANCEL", cw_step > 0 ? S_LARROW " BACK" : "", cw_step == 3 ? "SKIP" : "", "MEASURE");
}

static void draw_done(void) {
  char buf[64], r[40];
  draw_bar(NULL);
  clear_body();
  draw_strip();
  scr_text_scaled("DONE", X0, BIG_Y, 4, SCR_GOOD, SCR_BG);
  range_text(r, sizeof(r));
  chsnprintf(buf, sizeof(buf), "Correction is on for %s.", r);
  scr_text(buf, X0, SUB_Y, SCR_TEXT, SCR_BG);
  scr_text((cw_done_mask & (1 << 3)) ? "OPEN, SHORT, LOAD and THRU measured."
                                     : "OPEN, SHORT and LOAD measured, THRU skipped.",
           X0, SUB_Y + 18, SCR_TEXT, SCR_BG);
  scr_text("Save it to keep it after power-off: slot 0 is loaded at", X0, SUB_Y + 46, SCR_DIM, SCR_BG);
  scr_text("power-on. Unsaved, it is lost when the sweep changes.", X0, SUB_Y + 64, SCR_DIM, SCR_BG);
  if (cw_saved >= 0) {
    chsnprintf(buf, sizeof(buf), "Saved to slot %d.", cw_saved);
    draw_status(buf, SCR_GOOD);
    draw_keys("", "", "", "EXIT");
  } else {
    draw_status(cw_saved == -2 ? "Save failed." : NULL, SCR_BAD);
    draw_keys("EXIT", "SAVE 1", "SAVE 2", "SAVE 0");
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
  draw_status("Measuring, keep the standard connected...", SCR_ACCENT);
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
