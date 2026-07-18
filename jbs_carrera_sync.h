#ifndef JBS_CARRERA_SYNC_H
#define JBS_CARRERA_SYNC_H

/*
 * Tower CU sync input (D2 / INT0 on Nano).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include <Arduino.h>

/** F1 (start of sync pulse) = frame tick 0. */

void carreraTowerSyncMonitorBegin();
void carreraTowerSyncDriveBegin();
void carreraTowerSyncEnd();
void carreraTowerSyncService();

/** No edge for >2 s (LED / fault indication). */
bool carreraTowerSyncLinkFault();

/** True only after at least one recent F1 (within ~2 s). Use for UI — not the inverse of LinkFault. */
bool carreraTowerSyncOk();

#endif
