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
// Drawn again after the number pad, keeping band and target.
void antenna_resume(void);
// Called by the main loop when a full sweep has completed.
void antenna_on_sweep(void);
// Name of the band Antenna Check shows ("40m"), and its target in Hz.
const char *antenna_band_name(void);
int64_t antenna_target(void);
// The band (index into ham_bands[]) the next antenna_enter() opens.
void antenna_select(int band);
int  antenna_band(void);
// Touch and jog events while the screen is shown.
void antenna_process(UIHW::UIEvent evt);

// Provided by ui.cpp
bool ui_antenna_active(void);
