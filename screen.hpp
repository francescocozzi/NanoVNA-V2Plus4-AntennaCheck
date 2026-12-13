#pragma once
/*
 * Shared helpers for the full-screen pages (Antenna Check, calibration
 * wizard) of the NanoVNA V2 Plus4 firmware.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include <stdint.h>
#include "ili9341.hpp"
#include "common.hpp"

// ---- colours -------------------------------------------------------------
#define SCR_BG        RGB565(  0,   0,   0)
#define SCR_BAR       RGB565( 28,  28,  28)
#define SCR_KEY       RGB565( 45,  45,  45)
#define SCR_TEXT      RGB565(235, 235, 235)
#define SCR_DIM       RGB565(150, 150, 150)
#define SCR_ACCENT    RGB565(255, 200,   0)
#define SCR_GOOD      RGB565( 60, 220, 120)
#define SCR_WARN      RGB565(255, 140,   0)
#define SCR_BAD       RGB565(255,  60,  60)
#define SCR_GRID      RGB565( 70,  70,  70)

// ---- layout (480x320 landscape) ------------------------------------------
#define SCR_BAR_H     24
#define SCR_KEY_Y     284
#define SCR_KEY_H     36
#define SCR_KEY_W     120
#define SCR_KEYS      4

int  scr_text_width(const char *s, int scale);
void scr_text(const char *s, int x, int y, uint16_t fg, uint16_t bg);
// Scaled text drawn one font row at a time (fits the SPI buffer at any scale).
int  scr_text_scaled(const char *s, int x, int y, int scale, uint16_t fg, uint16_t bg);
// Soft key i (0..3) along the bottom. An empty label draws an empty slot.
void scr_key(int i, const char *label, bool primary);
// Index of the soft key under (x, y), or -1.
int  scr_key_at(int x, int y);
// Top bar with a title on the left.
void scr_bar(const char *title);
// CAL OK / CAL RANGE / NO CAL in the top bar, ending at x = right.
void scr_cal_label(int right);

// ---- RF values and their display --------------------------------------------
float    rf_swr(complexf gamma);                     // 99 for |gamma| >= 0.999
void     rf_z(complexf gamma, float *r, float *x);   // 50 ohm reference
uint16_t swr_color(float swr);                       // green, yellow, orange, red
void     fmt_mhz(char *buf, int len, int64_t hz);    // "14.175" (kHz resolution)
void     fmt_swr(char *buf, int len, float swr);     // "1.35", ">9.9"
// Five squares and EXCELLENT / GOOD / FAIR / POOR / BAD, 12 px high.
void     scr_rating(int x, int y, float swr);

// ---- lists (main menu, settings, band lists) -------------------------------
#define SCR_LIST_Y    (SCR_BAR_H + 4)
#define SCR_ROW_H     32
#define SCR_ROWS      ((SCR_KEY_Y - SCR_LIST_Y) / SCR_ROW_H)
// One row: number, label (large), value on the right (small).
void scr_list_row(int row, int num, const char *label, const char *value, bool selected);
void scr_list_blank(int row);
// Row under (x, y), or -1.
int  scr_list_row_at(int x, int y);

// ---- provided by app.cpp (only app.cpp may call into main2.cpp) ------------
void    ui_fullscreen_exit(void);       // back to the main menu
void    ui_open_page_antenna(void);     // Antenna Check
void    ui_set_sweep_range(int64_t start, int64_t stop);
int64_t ui_get_sweep(int type);         // ST_START, ST_STOP, ...
int64_t ui_frequency_at(int index);
void    ui_cal_collect(int type);       // CAL_OPEN, ...; result via calwiz_collected()
void    ui_cal_done(void);
int     ui_caldata_save(int slot);      // 0 on success
