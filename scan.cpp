/*
 * Multi-band Scan for the NanoVNA V2 Plus4: best SWR in every band of a group.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 *
 * Idea from NanoVNA-DipStick's Multi-band Scan (HamRadioDude); the code is
 * our own.
 *
 * The scan sweeps each band of the group from its lower to its upper edge,
 * one band after the other, and keeps the lowest SWR and where it is. A
 * minimum on a band edge is marked with an arrow: the dip is probably
 * outside the band. Keys: GROUP, SCAN, OPEN (the band in Antenna Check), MENU.
 */
#include "common.hpp"
#include "globals.hpp"
#include "ili9341.hpp"
#include "Font.h"
#include "plot.hpp"
#include "ui.hpp"
#include "scan.hpp"
#include "antenna.hpp"
#include "calwiz.hpp"
#include "screen.hpp"
#include "lang.hpp"
#include <mculib/printf.hpp>

using UIHW::UIEvent;

// ---- groups of bands (indexes into ham_bands[]) ----------------------------
// The groups follow the band list (antenna.hpp), which depends on the region.
static const char *const group_names[BG_COUNT] = { "HF", "VHF/UHF", T_GROUP_OTHER, "LoRa/ADS-B" };
#define GROUPS BG_COUNT

// ---- layout --------------------------------------------------------------
#define ROW_Y0    (SCR_BAR_H + 4)
#if !SCR_SMALL
#define ROW_H     25
#define NAME_X    16
#define RATE_X    120
#define VALUE_X   220
#define GROUP_X   200
#else
#define ROW_H     18
#define NAME_X    12
#define RATE_X    72
#define VALUE_X   136
#define GROUP_X   120
#endif

// ---- state ---------------------------------------------------------------
enum { R_NONE, R_DONE, R_SCANNING };
#define F_EDGE_LOW  1
#define F_EDGE_HIGH 2
#define F_NO_CAL    4

typedef struct {
  float   best;
  int32_t freq_khz;
  uint8_t state;
  uint8_t flags;
} scan_result_t;

static scan_result_t results[10];
static int8_t  sc_group;
static int8_t  sc_sel;
static int8_t  sc_current = -1;   // row being measured, -1 when idle
static uint8_t sc_skip;

const char *scan_group_name(void) { return group_names[sc_group]; }
int  scan_group(void) { return sc_group; }
void scan_set_group(int g) { if (g >= 0 && g < GROUPS) sc_group = g; }

static const ham_band_t *band_of_row(int r) { return &ham_bands[band_group_first(sc_group) + r]; }
// at most 10 rows fit; no group of any region has more
static int rows(void) { int n = band_group_count(sc_group); return n > 10 ? 10 : n; }

// ---- drawing -------------------------------------------------------------
static void draw_row(int r) {
  const scan_result_t *res = &results[r];
  bool sel = (r == sc_sel);
  int y = ROW_Y0 + r * ROW_H;
  uint16_t bg = sel ? SCR_BAR : SCR_BG;
  ili9341_fill(0, y, LCD_WIDTH, ROW_H - 1, bg);
  ili9341_fill(0, y + ROW_H - 1, LCD_WIDTH, 1, SCR_EDGE);
  if (sel) ili9341_fill(0, y, 5, ROW_H - 1, SCR_ACCENT);
  // long names (LoRa868, GMRS/FRS) at the normal size
  const char *name = band_of_row(r)->name;
  int ns = scr_text_width(name, 2) <= RATE_X - NAME_X - 6 ? 2 : 1;
  scr_text_scaled(name, NAME_X, y + (ROW_H - ns * FONT_GET_HEIGHT) / 2, ns,
                  sel ? SCR_ACCENT : SCR_TEXT, bg);
  int ty = y + (ROW_H - FONT_GET_HEIGHT) / 2;
  char buf[40], a[12], f[12];
  if (res->state == R_SCANNING) {
    scr_text(T_SCANNING, VALUE_X, ty, SCR_ACCENT, bg);
    return;
  }
  if (res->state != R_DONE) return;
  float s = res->best;
  uint16_t c = swr_color(s);
  int squares = s <= 1.2f ? 5 : s <= 1.5f ? 4 : s <= 2.0f ? 3 : s <= 3.0f ? 2 : 1;
  const int sq = SCR_RATE_SQ, sy = y + (ROW_H - sq) / 2;
  for (int i = 0; i < 5; i++)
    ili9341_fill(RATE_X + i * (sq + sq / 3), sy, sq, sq, i < squares ? c : SCR_OFF);
  fmt_swr(a, sizeof(a), s);
  fmt_mhz(f, sizeof(f), (int64_t)res->freq_khz * 1000);
  const char *edge = (res->flags & F_EDGE_LOW) ? " " S_LARROW " " T_EDGE :
                     (res->flags & F_EDGE_HIGH) ? " " S_RARROW " " T_EDGE : "";
  chsnprintf(buf, sizeof(buf), "%s @ %s%s", a, f, edge);
  scr_text(buf, VALUE_X, ty, c, bg);
  if (res->flags & F_NO_CAL)
    scr_text(T_NO_CAL_SHORT, LCD_WIDTH - 8 - scr_text_width(T_NO_CAL_SHORT, 1), ty, SCR_WARN, bg);
}

static void draw_bar(void) {
  char buf[32];
  scr_bar(T_SCAN_TITLE);
  if (sc_current >= 0)
    chsnprintf(buf, sizeof(buf), "%s  %d/%d", group_names[sc_group], sc_current + 1, rows());
  else
    chsnprintf(buf, sizeof(buf), "%s", group_names[sc_group]);
  scr_text(buf, GROUP_X, SCR_BAR_TY, SCR_TEXT, SCR_BAR);
  scr_cal_label(LCD_WIDTH - 8);
}

static void draw_all(void) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  draw_bar();
  for (int r = 0; r < rows(); r++) draw_row(r);
  scr_key(0, T_KEY_GROUP, false);
  scr_key(1, T_KEY_SCAN, false);
  scr_key(2, T_KEY_OPEN, true);
  scr_key(3, T_KEY_MENU, false);
}

// ---- scanning --------------------------------------------------------------
static void scan_band(int r) {
  sc_current = r;
  results[r].state = R_SCANNING;
  const ham_band_t *b = band_of_row(r);
  ui_set_sweep_range(b->start, b->stop);
  sc_skip = 1;            // the next completed sweep may still hold old points
  draw_row(r);
  draw_bar();
}

static void scan_start(void) {
  for (int r = 0; r < rows(); r++) results[r].state = R_NONE;
  draw_all();
  scan_band(0);
}

void scan_enter(void) {
  if (sc_sel >= rows()) sc_sel = 0;
  scan_start();
}

void scan_on_sweep(void) {
  if (sc_current < 0) return;
  if (sc_skip) { sc_skip--; return; }
  int n = sweep_points;
  int best_i = 0;
  float best = rf_swr(measured[0][0]);
  for (int i = 1; i < n; i++) {
    float s = rf_swr(measured[0][i]);
    if (s < best) { best = s; best_i = i; }
  }
  scan_result_t *res = &results[sc_current];
  res->best = best;
  res->freq_khz = (int32_t)((ui_frequency_at(best_i) + 500) / 1000);
  // as in Antenna Check: a minimum in the first or last 2% is the edge
  int edge = n / 50 > 1 ? n / 50 : 1;
  res->flags = 0;
  if (best_i <= edge) res->flags |= F_EDGE_LOW;
  else if (best_i >= n - 1 - edge) res->flags |= F_EDGE_HIGH;
  if (ui_cal_state() != 1) res->flags |= F_NO_CAL;
  res->state = R_DONE;
  int r = sc_current;
  draw_row(r);
  if (r + 1 < rows()) {
    scan_band(r + 1);
  } else {
    sc_current = -1;
    draw_bar();
  }
}

// ---- events ----------------------------------------------------------------
static void select_row(int r) {
  if (r < 0) r = rows() - 1;
  if (r >= rows()) r = 0;
  int old = sc_sel;
  sc_sel = r;
  draw_row(old);
  draw_row(r);
}

static void open_band(void) {
  antenna_select(band_group_first(sc_group) + sc_sel);
  ui_open_page_antenna();
}

void scan_process(UIEvent evt) {
  if (evt.isLeverLongPress()) { ui_fullscreen_exit(); return; }
  if (evt.isLeverClick())     { open_band(); return; }
  if (evt.isJog())            { select_row(sc_sel + (evt.isJogLeft() ? -1 : 1)); return; }
  if (!evt.isTouchPress()) return;
  int x, y;
  if (!touch_position(&x, &y)) return;
  switch (scr_key_at(x, y)) {
  case 0:
    sc_group = (sc_group + 1) % GROUPS;
    sc_sel = 0;
    scan_start();
    break;
  case 1: scan_start(); break;
  case 2: open_band(); break;
  case 3: ui_fullscreen_exit(); break;
  default:
    if (y >= ROW_Y0 && y < ROW_Y0 + rows() * ROW_H) {
      int r = (y - ROW_Y0) / ROW_H;
      if (r == sc_sel) open_band();
      else select_row(r);
    }
    break;
  }
}
