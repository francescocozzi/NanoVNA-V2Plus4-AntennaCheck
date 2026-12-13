#pragma once
/*
 * Tune Mode for the NanoVNA V2 Plus4: one frequency, measured live.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include <stdint.h>
#include "uihw.hpp"

void    tune_enter(void);
void    tune_on_sweep(void);
void    tune_process(UIHW::UIEvent evt);
int64_t tune_frequency(void);       // 0 until Tune Mode has been opened
// Settings kept across power-off (app.cpp).
int  tune_step(void);
void tune_restore(int64_t freq, int step);
