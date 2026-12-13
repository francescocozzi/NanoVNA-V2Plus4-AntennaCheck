#include "globals.hpp"
#include "ili9341.hpp"
#include <board.hpp>

volatile bool sweep_enabled = true;
int16_t vbat;

uint8_t registers[registerSize];

int16_t lastsaveid = 0;

config_t config = {
  .magic =             CONFIG_MAGIC,
  .app_len_cm =        0,
  .app_tune_step =     0,
  .app_spare =         { 0, 0 },
  .app_settings =      { 0, 0, 0, 0 },     // no magic: the pages use their defaults
#ifndef DISPLAY_ST7796
  .touch_cal =         { 1950, 1900, -90, -120 },  //{ 620, 600, 160, 190 }, // 2.8 display module
#else
  .touch_cal =         { 1977, 1945, -61, -91 },   // 4' display module
#endif
  .default_loadcal =   0,
  .app_tune_freq =     0,
  .ui_options =        0,
  .checksum =          0
};

properties_t current_props;

complexf measured[2][SWEEP_POINTS_MAX] alignas(8);

volatile EcalStates ecalState = ECAL_STATE_MEASURING;

__attribute__((used))
volatile int MEASUREMENT_NPERIODS_NORMAL = BOARD_MEASUREMENT_NPERIODS_NORMAL;
__attribute__((used))
volatile int MEASUREMENT_NPERIODS_CALIBRATING = BOARD_MEASUREMENT_NPERIODS_CALIBRATING;
__attribute__((used))
volatile int MEASUREMENT_ECAL_INTERVAL = BOARD_MEASUREMENT_ECAL_INTERVAL;
__attribute__((used))
volatile int MEASUREMENT_NWAIT_SWITCH = BOARD_MEASUREMENT_NWAIT_SWITCH;

uistat_t uistat = {
 digit: 6,
 digit_mode: 0,
 current_trace: 0,
 value: 0,
 lever_mode: LM_MARKER,
 previous_marker: 0,
 marker_search_mode: MarkerSearchModes::Max,
 marker_tracking: false,
 marker_delta: false
};

