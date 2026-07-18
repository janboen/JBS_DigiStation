#ifndef JBS_HELPERS_H
#define JBS_HELPERS_H

/*
 * JBS Digi Station — shared runtime helpers.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include <Arduino.h>
#include "jbs_state.h"

void resetAllOutputsAndSpeeds();
void printDebugConfig();

/** Short press (debounced) on PIN_NRF_CONNECT pull-up. */
void jbsHandleShortPress(uint32_t nowMs, void (*onShortPress)());

#endif
