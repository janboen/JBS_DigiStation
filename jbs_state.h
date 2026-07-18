#ifndef JBS_STATE_H
#define JBS_STATE_H

/*
 * JBS Digi Station — runtime mode flags (debug / test paths).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include <Arduino.h>
#include "jbs_config.h"
#include "jbs_debug_config.h"

extern bool carreraSimRunning;

inline bool carreraSimModeEnabled() {
    return DEBUG_MODE && CARRERA_SIM_MODE && !DEBUG_SPI_MONITOR;
}

inline bool cuSpiMonitorActive() {
    return DEBUG_MODE && DEBUG_SPI_MONITOR;
}

inline bool carreraSimModeActive() {
    return carreraSimModeEnabled() && carreraSimRunning;
}

inline bool carreraSlotScopeTestActive() {
    return DEBUG_MODE && !CARRERA_TICK_TEST && CHANNELS_UNDER_TEST == 10;
}

inline bool carreraAckOnlyActive() {
    return DEBUG_MODE && CARRERA_ACK_ONLY;
}

inline bool carreraTickTestActive() {
    return DEBUG_MODE && CARRERA_TICK_TEST;
}

#endif
