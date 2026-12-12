#pragma once
/*
 * Antenna Check screen for the NanoVNA V2 Plus4.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include <stdint.h>
#include "uihw.hpp"

// Ham band presets: band edges of the IARU Region 1 band plan, in Hz.
typedef struct {
  uint32_t start;
  uint32_t stop;
  const char *name;
} ham_band_t;

extern const ham_band_t ham_bands[];
extern const int ham_bands_count;

// Entered from the menu: draws the screen and sets the sweep.
void antenna_enter(void);
// Called by the main loop when a full sweep has completed.
void antenna_on_sweep(void);
// Touch and jog events while the screen is shown.
void antenna_process(UIHW::UIEvent evt);

// Provided by ui.cpp (only ui.cpp may call into main2.cpp)
bool ui_antenna_active(void);
void ui_antenna_exit(void);
void ui_set_sweep_range(int64_t start, int64_t stop);
int64_t ui_frequency_at(int index);
