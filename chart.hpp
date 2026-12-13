#pragma once
/*
 * Charts for the NanoVNA V2 Plus4: SWR, Smith and R + jX across a band,
 * with a marker.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include "uihw.hpp"

void        chart_enter(void);
void        chart_on_sweep(void);
void        chart_process(UIHW::UIEvent evt);
const char *chart_name(void);       // "SWR", "Smith", "R + jX"
// Settings kept across power-off (app.cpp).
int  chart_type(void);
void chart_set_type(int t);
