#pragma once
/*
 * Page manager and main menu of the NanoVNA V2 Plus4 Antenna Check firmware.
 * It replaces the classic NanoVNA user interface (ui.cpp, plot.cpp).
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include "uihw.hpp"

enum {
  PAGE_MENU,
  PAGE_ANTENNA,
  PAGE_CALWIZ,
  PAGE_SETTINGS,
  PAGE_TUNE,
  PAGE_SCAN,
  PAGE_CHART,
  PAGE_CABLE,
  PAGE_COAX,
  PAGE_KEYPAD,
};

// First page after power-on.
void app_start(void);
// Called by the main loop when a full sweep has completed.
void app_on_sweep(void);
// Shows a page (draws it from scratch).
void app_open(int page);
int  app_page(void);
