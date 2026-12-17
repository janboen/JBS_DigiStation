#ifndef JBS_DEBUG_CONFIG_H
#define JBS_DEBUG_CONFIG_H

/*
 * JBS Digi Station — compile-time debug and test flags.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include <Arduino.h>
#include "jbs_config.h"

// =============================================================================
// DEBUG & TEST — production: JBS_CFG_DEBUG_MODE false; TX = frame-bitmap.
// JBS_CFG_DEBUG_MODE = master (false disables all test paths; sub-flags ignored).
// =============================================================================

#define JBS_CFG_DEBUG_MODE            false
#define JBS_CFG_DEBUG_DIGITAL         false
#define JBS_CFG_DEBUG_SPI_MONITOR     false
#define JBS_CFG_DEBUG_NRF             false
#define JBS_CFG_DEBUG_BUTTON          false
#define JBS_CFG_HIDE_NRF_IN_DEBUG     false

/** Off = tick-test or NRF. On = simulated throttle/SW (do not combine with TICK_TEST). */
#define JBS_CFG_CARRERA_SIM_MODE      false
/** Scope: sync-ack only (~192 us), no slots. Off for tick-test. */
#define JBS_CFG_CARRERA_ACK_ONLY      false
/** All 6 slots: TICK_PATTERN; NRF pairing/runtime OK, no NRF throttle to CU. */
#define JBS_CFG_CARRERA_TICK_TEST     false
/** 8 data bits R1 R0 G3 G2 G1 G0 SW R2 (bit0..bit7); 0b00000000 = all zero */
#define JBS_CFG_CARRERA_TICK_PATTERN  0b00000000
/** Sim: 6 = all controllers R5..R0; 1..5 = subset. (10 = scope without tick-test) */
#define JBS_CFG_CHANNELS_UNDER_TEST   6
#define JBS_CFG_CARRERA_SIM_RUNNING   false

// Do not edit below (wired to firmware runtime variables).
// Runtime variables + printDebugConfig(): jbs_helpers.cpp

constexpr bool CARRERA_SIM_MODE = JBS_CFG_CARRERA_SIM_MODE;
constexpr bool CARRERA_ACK_ONLY = JBS_CFG_CARRERA_ACK_ONLY;
constexpr bool CARRERA_TICK_TEST = JBS_CFG_CARRERA_TICK_TEST;
constexpr uint8_t CARRERA_TICK_PATTERN = (uint8_t)(JBS_CFG_CARRERA_TICK_PATTERN & 0xFF);
static_assert(!CARRERA_ACK_ONLY || !CARRERA_TICK_TEST,
              "ACK_ONLY and TICK_TEST are mutually exclusive");
constexpr uint8_t CHANNELS_UNDER_TEST = JBS_CFG_CHANNELS_UNDER_TEST;
static_assert((CHANNELS_UNDER_TEST >= 1 && CHANNELS_UNDER_TEST <= 6) ||
                  CHANNELS_UNDER_TEST == 10,
              "CHANNELS_UNDER_TEST: 1..6 or 10 (scope slot test)");

extern bool DEBUG_MODE;
extern bool DEBUG_DIGITAL;
extern bool DEBUG_SPI_MONITOR;
extern bool DEBUG_NRF;
extern bool DEBUG_BUTTON;
extern bool HIDE_NRF_IN_DEBUG;
extern bool carreraSimRunning;

/** Print all debug settings on Serial (called at boot). */
void printDebugConfig();

#endif
