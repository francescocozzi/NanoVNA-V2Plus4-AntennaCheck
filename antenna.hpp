#pragma once
/*
 * Antenna Check screen for the NanoVNA V2 Plus4.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include <stdint.h>
#include "uihw.hpp"

// Band presets, in Hz. The list depends on the IARU region chosen in
// Settings: ham bands first (HF, then VHF/UHF), then other services and
// LoRa / ADS-B, which are the same in every region.
enum { BG_HF, BG_VUHF, BG_OTHER, BG_LORA, BG_COUNT };
typedef struct {
  uint32_t start;
  uint32_t stop;
  const char *name;
  uint8_t group;              // BG_*
} ham_band_t;

#define HAM_BANDS_MAX 28
extern ham_band_t ham_bands[HAM_BANDS_MAX];
extern int ham_bands_count;
// Ham bands only (groups HF and VHF/UHF): the first ham_bands_ham entries.
extern int ham_bands_ham;
// First band of a group and how many it has.
int  band_group_first(int g);
int  band_group_count(int g);
// IARU region 1..3; changing it rebuilds the list and keeps the band shown
// in Antenna Check when the new region has one of the same name.
int  band_region(void);
void band_set_region(int r);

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
