#ifndef JBS_CARRERA_BUS_H
#define JBS_CARRERA_BUS_H

/*
 * Carrera Tower IR on CU Data In (D4).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include <Arduino.h>

/**
 * Timer1 ISR: bitmap lookup + pin only. Bitmap build: carreraBusService() in loop.
 * Pairing: sync-ack + idle HIGH (no slot bursts).
 */

void carreraBusBegin(uint8_t dataPin);
void carreraBusSetController(uint8_t controllerId, uint8_t throttle4bit, bool laneChange);
void carreraBusSetControllerTransmit(uint8_t controllerId, bool transmit);
void carreraBusCommitSnapshot();
void carreraBusEnable(bool enabled);
bool carreraBusIsEnabled();
void carreraBusService();
bool carreraBusIsNrfPollSafe();

void carreraBusSetNrfPairingActive(bool active);
bool carreraBusIsNrfPairingActive();

void carreraBusOnSyncFrameIsr();
void carreraBusSyncAckOnly();
void carreraBusSyncF1Begin();
void carreraBusOnSyncLostIsr();

void carreraBusGetControllerBits(uint8_t controllerId, uint8_t throttle4bit, bool laneChange,
                             uint8_t logicalBits[8]);

#endif
