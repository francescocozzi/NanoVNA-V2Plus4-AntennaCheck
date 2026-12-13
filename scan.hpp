#pragma once
/*
 * Multi-band Scan for the NanoVNA V2 Plus4: best SWR in every band of a group.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include "uihw.hpp"

void        scan_enter(void);
void        scan_on_sweep(void);
void        scan_process(UIHW::UIEvent evt);
const char *scan_group_name(void);
// Settings kept across power-off (app.cpp).
int  scan_group(void);
void scan_set_group(int g);
