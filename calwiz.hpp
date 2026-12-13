#pragma once
/*
 * Guided calibration wizard for the NanoVNA V2 Plus4.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include "uihw.hpp"

// Draws the wizard. to_antenna: go back to Antenna Check when it ends.
void calwiz_enter(bool to_antenna);
// Touch and jog events while the wizard is shown.
void calwiz_process(UIHW::UIEvent evt);
// Called by ui.cpp when the standard being measured has been collected.
void calwiz_collected(void);

// Provided by ui.cpp
void ui_open_calwiz(bool to_antenna);
void ui_calwiz_exit(bool to_antenna);
int  ui_sweep_points(void);
void ui_cal_reset(void);
void ui_cal_abort(void);            // back to the calibration loaded at power-on
// 0: no correction; 1: correction on; 2: on, but the sweep goes outside
// the range of the saved calibration it is interpolated from.
int  ui_cal_state(void);
