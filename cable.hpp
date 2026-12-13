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
void        coax_on_sweep(void);
void        coax_process(UIHW::UIEvent evt);
