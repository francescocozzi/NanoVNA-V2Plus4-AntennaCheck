#pragma once
/*
 * Cable Check and Coax Test for the NanoVNA V2 Plus4.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include "uihw.hpp"

// Cable Check: length from the velocity factor, far end, loss.
void        cable_enter(void);
void        cable_on_sweep(void);
void        cable_process(UIHW::UIEvent evt);
const char *cable_coax_name(void);

// Coax Test: Z0 from open and short, velocity factor from your length.
void        coax_enter(void);
void        coax_resume(void);      // after the number pad
void        coax_on_sweep(void);
void        coax_process(UIHW::UIEvent evt);
// Settings kept across power-off (app.cpp).
int  cable_coax(void);
void cable_set_coax(int c);
int  cable_custom_vf(void);       // x 1000
void cable_set_custom_vf(int v);
int  coax_length_cm(void);
void coax_set_length_cm(int cm);
