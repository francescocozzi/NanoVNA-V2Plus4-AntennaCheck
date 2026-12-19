/*
 * Page manager and main menu of the NanoVNA V2 Plus4 Antenna Check firmware.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. See COPYING.
 *
 * It replaces the classic NanoVNA user interface (ui.cpp and plot.cpp of
 * the upstream firmware): every screen is one of our full-screen pages,
 * starting from a main menu in the style of NanoVNA-DipStick. The touch
 * calibration, version and message screens are adapted from ui.cpp
 * (Copyright (c) 2014-2015, TT@Zeta and the NanoVNA V2 authors, GPL v3).
 */
#include <string.h>
#include "common.hpp"
#include "main.hpp"
#include "flash.hpp"
#include "globals.hpp"
#include "ili9341.hpp"
#include "Font.h"
#include "plot.hpp"
#include "ui.hpp"
#include "board.hpp"
#include <mculib/message_log.hpp>
#include <mculib/printf.hpp>
#include "gitversion.hpp"
#include "app.hpp"
#include "antenna.hpp"
#include "qr_codes.hpp"
#include "calwiz.hpp"
#include "tune.hpp"
#include "scan.hpp"
#include "chart.hpp"
#include "cable.hpp"
#include "keypad.hpp"
#include "screen.hpp"
#include "lang.hpp"

using UIHW::UIEvent;
using UIHW::UIEventButtons;
using UIHW::UIEventTypes;

static int8_t page = PAGE_MENU;
static bool   usb_mode;

// ---- synchronous event polling (touch calibration, info screens) -----------
static bool    uiEventsEnabled = true;
static UIEvent lastUIEvent = {};

void uiEnableProcessing(void)  { uiEventsEnabled = true; }
void uiDisableProcessing(void) { uiEventsEnabled = false; }

static UIEvent uiWaitEvent() {
  while (lastUIEvent.type == UIEventTypes::None)
    UIActions::application_doSingleEvent();
  UIEvent ret = lastUIEvent;
  lastUIEvent = {};
  return ret;
}

static void wait_touch_or_click(void) {
  while (true) {
    UIEvent evt = uiWaitEvent();
    if (evt.isTouchPress() || evt.isLeverClick())
      break;
  }
}

// ---- touch -----------------------------------------------------------------
bool touch_position(int *x, int *y)
{
  uint16_t touchX, touchY;
  if (!UIHW::touchPosition(touchX, touchY))
    return false;
  *x = (int(touchX) - config.touch_cal[0]) * 16 / config.touch_cal[2];
  *y = (int(touchY) - config.touch_cal[1]) * 16 / config.touch_cal[3];
  if (config.ui_options & UI_OPTIONS_FLIP) {
    *x = LCD_WIDTH  - *x;
    *y = LCD_HEIGHT - *y;
  }
  return true;
}

static void touch_corner(bool lower_right, uint16_t *tx, uint16_t *ty) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  scr_bar(T_TOUCH_CAL_TITLE);
  const char *msg = lower_right ? T_TOUCH_LOWER_RIGHT
                                : T_TOUCH_UPPER_LEFT;
  scr_text(msg, (LCD_WIDTH - scr_text_width(msg, 1)) / 2, LCD_HEIGHT / 2, SCR_TEXT, SCR_BG);
  if (lower_right) {
    ili9341_fill(LCD_WIDTH - 3, LCD_HEIGHT - 32, 3, 32, SCR_ACCENT);
    ili9341_fill(LCD_WIDTH - 32, LCD_HEIGHT - 3, 32, 3, SCR_ACCENT);
  } else {
    ili9341_fill(0, 0, 3, 32, SCR_ACCENT);
    ili9341_fill(0, 0, 32, 3, SCR_ACCENT);
  }
  UIEvent evt;
  do {
    evt = uiWaitEvent();
    if (evt.isTouchPress())
      UIHW::touchPosition(*tx, *ty);
  } while (!evt.isTouchRelease());
}

void touch_cal_exec(void)
{
  uint16_t x1 = 0, x2 = 0, y1 = 0, y2 = 0, t;
  uiDisableProcessing();
  touch_corner(false, &x1, &y1);
  touch_corner(true, &x2, &y2);
  // the raw coordinates do not follow the flip: swap them back
  if (config.ui_options & UI_OPTIONS_FLIP) {
    t = x1; x1 = x2; x2 = t;
    t = y1; y1 = y2; y2 = t;
  }
  config.touch_cal[0] = x1;
  config.touch_cal[1] = y1;
  config.touch_cal[2] = (x2 - x1) * 16 / LCD_WIDTH;
  config.touch_cal[3] = (y2 - y1) * 16 / LCD_HEIGHT;
  UIActions::printTouchCal();
  uiEnableProcessing();
}

// ---- info screens ------------------------------------------------------------
static void info_screen(const char *title) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  scr_bar(title);
  ili9341_set_foreground(SCR_TEXT);
  ili9341_set_background(SCR_BG);
}

// One QR code, black on a white square with the 4-module quiet zone, at
// (x, y) and at most box pixels wide; returns the side drawn.
static int draw_qr(const qr_code_t *q, int x, int y, int box) {
  int n = q->size, scale = box / (n + 8);
  if (scale < 1) scale = 1;
  int side = (n + 8) * scale;
  ili9341_fill(x, y, side, side, RGB565(255, 255, 255));
  for (int r = 0; r < n; r++)
    for (int c = 0; c < n; c++) {
      int i = r * n + c;
      if (q->bits[i >> 3] & (0x80 >> (i & 7)))
        ili9341_fill(x + (c + 4) * scale, y + (r + 4) * scale, scale, scale, RGB565(0, 0, 0));
    }
  return side;
}

// Second page of About: the user guide and the support page, as QR codes.
static void show_qr_codes(void)
{
  info_screen(T_QR_TITLE);
  const int gap = 8, top = SCR_BAR_H + gap;
  const int cap = FONT_STR_HEIGHT + 4;                     // caption under each code
  int box = (LCD_WIDTH - 3 * gap) / 2;
  if (box > SCR_KEY_Y - top - cap) box = SCR_KEY_Y - top - cap;
  const qr_code_t *codes[2] = { &qr_guide, &qr_coffee };
  const char *caps[2] = { T_QR_GUIDE, T_QR_COFFEE };
  int cap_y = 0;                                          // captions on one line
  for (int k = 0; k < 2; k++) {
    int n = codes[k]->size, side = (n + 8) * (box / (n + 8));
    if (top + side + 4 > cap_y) cap_y = top + side + 4;
  }
  for (int k = 0; k < 2; k++) {
    int cx = gap + k * (box + gap);                       // left of this half
    int n = codes[k]->size, side = (n + 8) * (box / (n + 8));
    draw_qr(codes[k], cx + (box - side) / 2, top, box);
    scr_text(caps[k], cx + (box - scr_text_width(caps[k], 1)) / 2, cap_y, SCR_ACCENT, SCR_BG);
  }
  scr_text_wrap(T_TOUCH_TO_GO_BACK, 8, SCR_KEY_Y + 8, LCD_WIDTH - 16, SCR_DIM, SCR_BG);
  wait_touch_or_click();
}

static void show_version(void)
{
  uiDisableProcessing();
  info_screen(T_ABOUT_TITLE);
  int x = 8, y = SCR_BAR_H + 8;
  uint32_t *deviceID = (uint32_t *)0x1FFFF7E8;
  char buf[64];
  scr_text_scaled(T_ANTENNA_CHECK, x, y, 2, SCR_ACCENT, SCR_BG);
  y += 2 * FONT_GET_HEIGHT + 8;
  static const char *const lines[] = {
    T_ABOUT_LINE1,
#if !SCR_SMALL
    "https://github.com/francescocozzi/NanoVNA-V2Plus4-AntennaCheck",
#else
    "github.com/francescocozzi/",
    "  NanoVNA-V2Plus4-AntennaCheck",
#endif
    T_ABOUT_LINE2,
    T_ABOUT_LINE3,
    "",
    T_VERSION_LABEL GITVERSION,
    T_BUILD_TIME_LABEL __DATE__ " " __TIME__,
    T_BOARD_LABEL BOARD_NAME,
  };
  for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
    y = lines[i][0] ? scr_text_wrap(lines[i], x, y, LCD_WIDTH - 2 * x, SCR_TEXT, SCR_BG) : y + SCR_LINE_H / 2;
  chsnprintf(buf, sizeof(buf), "SN: %08x-%08x-%08x", deviceID[0], deviceID[1], deviceID[2]);
  scr_text_wrap(buf, x, y, LCD_WIDTH - 2 * x, SCR_TEXT, SCR_BG);
  scr_text_wrap(T_TOUCH_FOR_QR, x, SCR_KEY_Y + 8, LCD_WIDTH - 2 * x, SCR_DIM, SCR_BG);
  wait_touch_or_click();
  show_qr_codes();
  uiEnableProcessing();
}

void show_dmesg(void)
{
  uiDisableProcessing();
  info_screen(T_MESSAGES_TITLE);
  const int maxLines = (LCD_HEIGHT - SCR_BAR_H - 4) / (SCR_SMALL ? 10 : 13);
  const char *msg = dmesg();
  const char *end = msg + strlen(msg);
  // keep only the last maxLines lines
  const char *pos = end - 1;
  const char *lines[maxLines];
  int next = maxLines - 1;
  while (pos >= msg && pos < end) {
    if (*pos == '\n') {
      lines[next--] = pos + 1;
      if (next < 0) break;
    }
    pos--;
  }
  if (next >= 0) lines[next--] = msg;
  int y = SCR_BAR_H + 4;
  for (int i = next + 1; i < maxLines; i++) {
    int len = (i < maxLines - 1) ? (lines[i + 1] - lines[i]) : (end - lines[i]);
    if (len > 0) len--;
    ili9341_drawstring(lines[i], len, 8, y);
    y += SCR_SMALL ? 10 : 13;
  }
  wait_touch_or_click();
  uiEnableProcessing();
}

void show_message(const char *title, const char *message, int fg, int bg)
{
  (void)fg; (void)bg;
  info_screen(title);
  scr_text_wrap(message, 8, SCR_BAR_H + 12, LCD_WIDTH - 16, SCR_TEXT, SCR_BG);
}

void ui_enter_bootload(void)
{
  uiDisableProcessing();
  info_screen(T_FW_UPDATE_TITLE);
  int y = SCR_BAR_H + 12;
  y = scr_text_wrap(T_DFU_LINE1, 8, y, LCD_WIDTH - 16, SCR_TEXT, SCR_BG);
  y = scr_text_wrap(T_DFU_LINE2, 8, y, LCD_WIDTH - 16, SCR_TEXT, SCR_BG);
  scr_text_wrap(T_DFU_LINE3, 8, y, LCD_WIDTH - 16, SCR_TEXT, SCR_BG);
  UIActions::enterBootload();
}

void ui_mode_usb(void)
{
  usb_mode = true;
  info_screen(T_USB_MODE);
  const int y = LCD_HEIGHT / 4, s = SCR_SMALL ? 3 : 4;
  scr_text_scaled(T_USB_MODE, 8, y, s, SCR_ACCENT, SCR_BG);
  int y2 = scr_text_wrap(T_USB_LINE1, 8, y + s * FONT_GET_HEIGHT + 20, LCD_WIDTH - 16, SCR_TEXT, SCR_BG);
  scr_text_wrap(T_USB_LINE2, 8, y2, LCD_WIDTH - 16, SCR_TEXT, SCR_BG);
}

void ui_mode_normal(void)
{
  usb_mode = false;
  app_open(page);
}

// ---- actions used by the pages (only this file calls into main2.cpp) ------
// Sweeps to drop after a change of range, before the pages see them. The
// sweep runs in the closed system layer and points measured with the old
// range can still arrive in the first complete sweep after the change and,
// at times, in the second: the pages drop one more themselves.
static uint8_t app_settle;

void ui_set_sweep_range(int64_t start, int64_t stop)
{
  app_settle = 1;
  // never leave START above STOP in between
  if (start > UIActions::get_sweep_frequency(ST_STOP)) {
    UIActions::set_sweep_frequency(ST_STOP, stop);
    UIActions::set_sweep_frequency(ST_START, start);
  } else {
    UIActions::set_sweep_frequency(ST_START, start);
    UIActions::set_sweep_frequency(ST_STOP, stop);
  }
}

int64_t ui_frequency_at(int index) { return UIActions::frequencyAt(index); }
int64_t ui_get_sweep(int type)     { return UIActions::get_sweep_frequency(type); }
int  ui_sweep_points(void)         { return sweep_points; }
void ui_cal_reset(void)            { UIActions::cal_reset(); }
void ui_cal_done(void)             { UIActions::cal_done(); }
int  ui_caldata_save(int slot)     { return UIActions::caldata_save(slot); }

void ui_cal_collect(int type)
{
  UIActions::enable_refresh(true);   // a paused sweep would never finish collecting
  UIActions::cal_collect(type);
}

void ui_cal_abort(void)
{
  if (UIActions::caldata_recall(0) != 0)
    UIActions::cal_reset();
  UIActions::cal_abort();   // after the recall, which replaces the measurement mode
}

int ui_cal_state(void)
{
  if (!(cal_status & CALSTAT_APPLY))
    return 0;
  if (cal_status & CALSTAT_INTERPOLATED) {
    const properties_t *ref = caldata_reference();
    if (ref && (ui_get_sweep(ST_START) < ref->startFreqHz() ||
                ui_get_sweep(ST_STOP) > ref->stopFreqHz()))
      return 2;
  }
  return 1;
}

void ui_cal_collected(void)
{
  if (page == PAGE_CALWIZ)
    calwiz_collected();
}

bool ui_antenna_active(void)       { return page == PAGE_ANTENNA; }
static void settings_store(void);
void ui_fullscreen_exit(void)      { settings_store(); app_open(PAGE_MENU); }
void ui_open_page_antenna(void)    { app_open(PAGE_ANTENNA); }

// The number pad is drawn over a page; when it closes the page is drawn
// again with its state kept (Antenna Check and Coax Test would reset it
// if entered anew).
static int8_t kp_return = PAGE_MENU;
void ui_keypad_shown(void) { kp_return = page; page = PAGE_KEYPAD; }
void ui_keypad_closed(void)
{
  page = kp_return;
  switch (page) {
  case PAGE_ANTENNA: antenna_resume(); break;
  case PAGE_COAX:    coax_resume(); break;
  default:           app_open(page); break;
  }
}

void ui_open_calwiz(bool to_antenna)
{
  page = PAGE_CALWIZ;
  calwiz_enter(to_antenna);
}

void ui_calwiz_exit(bool to_antenna)
{
  app_open(to_antenna ? PAGE_ANTENNA : PAGE_MENU);
}

// ---- lists: main menu and settings ------------------------------------------
typedef struct {
  const char *title;
  uint8_t count;
  const char *const *labels;
  void (*value)(int i, char *buf, int len);
  void (*open)(int i);
  const char *open_key;
  bool back;                      // BACK goes to the main menu
} list_t;

static const list_t *cur_list;
static int8_t list_sel, list_top;

static void list_row(int i) {
  int r = i - list_top;
  if (r < 0 || r >= SCR_ROWS) return;
  char v[24];
  v[0] = 0;
  if (cur_list->value) cur_list->value(i, v, sizeof(v));
  scr_list_row(r, i + 1, cur_list->labels[i], v, i == list_sel);
}

static void list_draw(void) {
  ili9341_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, SCR_BG);
  scr_bar(cur_list->title);
  if (cur_list->back) {
    // nothing on the right of the bar
  } else {
    int st = ui_cal_state();
    const char *s = st == 1 ? T_CAL_OK : st == 2 ? T_CAL_RANGE : T_NO_CAL;
    scr_text(s, LCD_WIDTH - 8 - scr_text_width(s, 1), SCR_BAR_TY, st == 1 ? SCR_GOOD : SCR_WARN, SCR_BAR);
  }
  for (int r = 0; r < SCR_ROWS; r++) {
    if (list_top + r < cur_list->count) list_row(list_top + r);
    else scr_list_blank(r);
  }
  // same order as the buttons under the screen: left, push, right
  scr_key(0, T_KEY_UP, false);
  scr_key(1, cur_list->open_key, true);
  scr_key(2, T_KEY_DOWN, false);
  scr_key(3, cur_list->back ? T_KEY_BACK : "", false);
}

static void list_select(int i) {
  if (i < 0) i = cur_list->count - 1;
  if (i >= cur_list->count) i = 0;
  int old = list_sel;
  list_sel = i;
  if (i < list_top || i >= list_top + SCR_ROWS) {
    list_top = i < list_top ? i : i - SCR_ROWS + 1;
    list_draw();
    return;
  }
  list_row(old);
  list_row(i);
}

static void list_show(const list_t *l) {
  if (cur_list != l) {
    cur_list = l;
    list_sel = 0;
    list_top = 0;
  }
  list_draw();
}

static void list_process(UIEvent evt) {
  if (evt.isJog()) {
    list_select(list_sel + (evt.isJogLeft() ? -1 : 1));
    return;
  }
  if (evt.isLeverClick()) {
    cur_list->open(list_sel);
    return;
  }
  if (evt.isLeverLongPress()) {
    if (cur_list->back) app_open(PAGE_MENU);
    return;
  }
  if (!evt.isTouchPress()) return;
  int x, y;
  if (!touch_position(&x, &y)) return;
  int key = scr_key_at(x, y);
  if (key == 0) list_select(list_sel - 1);
  else if (key == 1) cur_list->open(list_sel);
  else if (key == 2) list_select(list_sel + 1);
  else if (key == 3 && cur_list->back) app_open(PAGE_MENU);
  else if (key < 0) {
    int r = scr_list_row_at(x, y);
    if (r >= 0 && list_top + r < cur_list->count) {
      list_select(list_top + r);
      cur_list->open(list_sel);
    }
  }
}

// ---- main menu -----------------------------------------------------------------
enum { M_ANTENNA, M_SCAN, M_TUNE, M_CHART, M_CABLE, M_COAX, M_CALIBRATE, M_SETTINGS, M_COUNT };
static const char *const menu_labels[M_COUNT] = {
  T_ANTENNA_CHECK, T_MULTIBAND_SCAN, T_TUNE_MODE, T_CHARTS, T_CABLE_CHECK, T_COAX_TEST,
  T_CALIBRATE, T_SETTINGS,
};

static void menu_value(int i, char *buf, int len) {
  switch (i) {
  case M_ANTENNA:
    chsnprintf(buf, len, "%s", antenna_band_name());
    break;
  case M_SCAN:
    chsnprintf(buf, len, "%s", scan_group_name());
    break;
  case M_TUNE: {
    int64_t f = tune_frequency();
    if (f == 0) f = antenna_target();
    char m[16];
    fmt_mhz(m, sizeof(m), f);
    chsnprintf(buf, len, "%s MHz", m);
    break;
  }
  case M_CHART:
    chsnprintf(buf, len, "%s, %s", chart_name(), antenna_band_name());
    break;
  case M_CABLE:
    chsnprintf(buf, len, "%s", cable_coax_name());
    break;
  case M_COAX:
    chsnprintf(buf, len, T_Z0_AND_VF);
    break;
  case M_CALIBRATE:
    chsnprintf(buf, len, "OPEN SHORT LOAD");
    break;
  }
}

static void menu_open(int i) {
  switch (i) {
  case M_ANTENNA:   app_open(PAGE_ANTENNA); break;
  case M_SCAN:      app_open(PAGE_SCAN); break;
  case M_TUNE:      app_open(PAGE_TUNE); break;
  case M_CHART:     app_open(PAGE_CHART); break;
  case M_CABLE:     app_open(PAGE_CABLE); break;
  case M_COAX:      app_open(PAGE_COAX); break;
  case M_CALIBRATE: ui_open_calwiz(false); break;
  case M_SETTINGS:  app_open(PAGE_SETTINGS); break;
  }
}

static const list_t main_menu = {
  T_MAIN_MENU_TITLE, M_COUNT, menu_labels, menu_value, menu_open, T_KEY_OPEN, false,
};

// ---- settings --------------------------------------------------------------------
enum { S_TOUCH, S_SCREEN, S_THEME, S_REGION, S_MESSAGES, S_ABOUT, S_DFU, S_COUNT };
static const char *const settings_labels[S_COUNT] = {
  T_TOUCH_CALIBRATION, T_SCREEN, T_THEME, T_IARU_REGION, T_MESSAGES, T_ABOUT, T_FIRMWARE_UPDATE,
};
static const char *const region_names[3] = { T_REGION_1, T_REGION_2, T_REGION_3 };
static const char *const theme_names[THEME_COUNT] = { T_THEME_DARK, T_THEME_DAY, T_THEME_NIGHT };
static bool dfu_armed;

static void settings_value(int i, char *buf, int len) {
  switch (i) {
  case S_SCREEN:
    chsnprintf(buf, len, "%s", (config.ui_options & UI_OPTIONS_FLIP) ? T_UPSIDE_DOWN : T_NORMAL);
    break;
  case S_THEME:
    chsnprintf(buf, len, "%s", theme_names[scr_theme()]);
    break;
  case S_REGION:
    chsnprintf(buf, len, "%s", region_names[band_region() - 1]);
    break;
  case S_MESSAGES:
    chsnprintf(buf, len, T_LOG);
    break;
  case S_DFU:
    chsnprintf(buf, len, "%s", dfu_armed ? T_PRESS_AGAIN : T_DFU_MODE);
    break;
  }
}

static void settings_open(int i) {
  if (i != S_DFU) dfu_armed = false;
  switch (i) {
  case S_TOUCH:
    touch_cal_exec();
    UIActions::config_save();
    break;
  case S_SCREEN:
    config.ui_options ^= UI_OPTIONS_FLIP;
    ili9341_set_flip(config.ui_options & UI_OPTIONS_FLIP, config.ui_options & UI_OPTIONS_FLIP);
    UIActions::config_save();
    break;
  case S_THEME:
    // stored with the other settings when back at the main menu
    scr_set_theme((scr_theme() + 1) % THEME_COUNT);
    break;                        // the whole page, in the new colours
  case S_REGION:
    // stored with the other settings when back at the main menu
    band_set_region(band_region() % 3 + 1);
    list_row(i);
    return;
  case S_MESSAGES:
    show_dmesg();
    break;
  case S_ABOUT:
    show_version();
    break;
  case S_DFU:
    if (dfu_armed) ui_enter_bootload();
    dfu_armed = true;
    list_row(i);
    return;
  }
  list_draw();
}

static const list_t settings_menu = {
  T_SETTINGS_TITLE, S_COUNT, settings_labels, settings_value, settings_open, T_KEY_CHANGE, true,
};

// ---- pages ---------------------------------------------------------------------
int app_page(void) { return page; }

void app_open(int p)
{
  if (page == PAGE_SETTINGS && p == PAGE_MENU) settings_store();   // the region
  page = p;
  dfu_armed = false;
  switch (p) {
  case PAGE_ANTENNA:  antenna_enter(); break;
  case PAGE_CALWIZ:   calwiz_enter(false); break;
  case PAGE_TUNE:     tune_enter(); break;
  case PAGE_SCAN:     scan_enter(); break;
  case PAGE_CHART:    chart_enter(); break;
  case PAGE_CABLE:    cable_enter(); break;
  case PAGE_COAX:     coax_enter(); break;
  case PAGE_SETTINGS: list_show(&settings_menu); break;
  default:            page = PAGE_MENU; list_show(&main_menu); break;
  }
}

// ---- settings kept across power-off --------------------------------------
// Packed into config fields the classic UI used to have (see common.hpp) and
// written to flash only when back at the main menu, and only if changed, to
// spare the flash.
// app_spare[0] holds the IARU region (bits 0-3) and the theme (bits 4-7),
// tagged: older builds left it unused (or holding an old menu colour), and
// then region 1 and the dark theme apply. Builds before the themes wrote
// the region alone, which reads as the dark theme.
#define REGION_TAG 0x5200
static void settings_load(void)
{
  // the region first: the band index below is into its band list
  uint16_t r = config.app_spare[0];
  bool tagged = (r & 0xff00) == REGION_TAG;
  band_set_region(tagged ? r & 0x0f : 1);
  scr_set_theme(tagged ? (r >> 4) & 0x0f : THEME_DARK);
  const uint16_t *s = config.app_settings;
  if (s[0] != APP_SETTINGS_MAGIC) return;      // never saved: defaults
  int band = s[1] & 0xff;
  // saved before the regions: 2m and 70cm were 11 and 12, 4m now comes first
  if (!tagged && band >= 11) band++;
  if (band < ham_bands_count) antenna_select(band);
  chart_set_type(s[1] >> 8);
  cable_set_coax(s[2] & 0xff);
  scan_set_group(s[2] >> 8);
  cable_set_custom_vf(s[3]);
  coax_set_length_cm(config.app_len_cm);
  tune_restore((int64_t)config.app_tune_freq * 100, config.app_tune_step);
}

static void settings_store(void)
{
  uint16_t s[4] = {
    APP_SETTINGS_MAGIC,
    (uint16_t)(antenna_band() | chart_type() << 8),
    (uint16_t)(cable_coax() | scan_group() << 8),
    (uint16_t)cable_custom_vf(),
  };
  uint16_t reg = (uint16_t)(REGION_TAG | scr_theme() << 4 | band_region());
  uint16_t len = (uint16_t)coax_length_cm();
  uint16_t step = (uint16_t)tune_step();
  uint32_t freq = (uint32_t)(tune_frequency() / 100);
  bool same = reg == config.app_spare[0] &&
              len == config.app_len_cm && step == config.app_tune_step &&
              freq == config.app_tune_freq;
  for (int i = 0; i < 4; i++) same = same && s[i] == config.app_settings[i];
  if (same) return;
  for (int i = 0; i < 4; i++) config.app_settings[i] = s[i];
  config.app_spare[0] = reg;
  config.app_len_cm = len;
  config.app_tune_step = step;
  config.app_tune_freq = freq;
  UIActions::config_save();
}

void app_start(void)
{
  settings_load();
  app_open(PAGE_MENU);
}

void app_on_sweep(void)
{
  if (usb_mode) return;
  if (app_settle) { app_settle--; return; }
  if (page == PAGE_ANTENNA) antenna_on_sweep();
  else if (page == PAGE_TUNE) tune_on_sweep();
  else if (page == PAGE_SCAN) scan_on_sweep();
  else if (page == PAGE_CHART) chart_on_sweep();
  else if (page == PAGE_CABLE) cable_on_sweep();
  else if (page == PAGE_COAX) coax_on_sweep();
}

void ui_process(UIEvent evt)
{
  // if the display is flipped, flip jog left/right too
  if (config.ui_options & UI_OPTIONS_FLIP) {
    if (evt.button == UIEventButtons::LeverLeft)
      evt.button = UIEventButtons::LeverRight;
    else if (evt.button == UIEventButtons::LeverRight)
      evt.button = UIEventButtons::LeverLeft;
  }
  if (!uiEventsEnabled) {
    lastUIEvent = evt;
    return;
  }
  lastUIEvent = {};

  if (usb_mode) {
    if (evt.isLeverLongPress())
      UIActions::reconnectUSB();
    return;
  }
  switch (page) {
  case PAGE_ANTENNA: antenna_process(evt); break;
  case PAGE_CALWIZ:  calwiz_process(evt); break;
  case PAGE_TUNE:    tune_process(evt); break;
  case PAGE_SCAN:    scan_process(evt); break;
  case PAGE_CHART:   chart_process(evt); break;
  case PAGE_CABLE:   cable_process(evt); break;
  case PAGE_COAX:    coax_process(evt); break;
  case PAGE_KEYPAD:  keypad_process(evt); break;
  default:           list_process(evt); break;
  }
}
