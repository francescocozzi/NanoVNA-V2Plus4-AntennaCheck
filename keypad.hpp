#pragma once
/*
 * Number pad for the NanoVNA V2 Plus4: frequencies and lengths typed in.
 * Copyright (C) 2026 Francesco Cozzi IZ7KHR
 * GPL v3 or later, see COPYING.
 */
#include <stdint.h>
#include "uihw.hpp"

// Called with the value typed, in units of 10^-decimals of what the user
// types (decimals 6 and MHz typed: Hz; decimals 2 and m typed: cm).
typedef void (*keypad_done_fn)(int64_t value);

// Shows the pad over the current page. On OK (and a value within min..max)
// calls done, then the page comes back; CANCEL brings it back unchanged.
void keypad_open(const char *title, const char *unit, int decimals,
                 int64_t min, int64_t max, int64_t now, keypad_done_fn done);
void keypad_process(UIHW::UIEvent evt);

// Provided by app.cpp
void ui_keypad_shown(void);     // the pad takes the events
void ui_keypad_closed(void);    // back to the page that opened it
