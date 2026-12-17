#ifndef JBS_DISPLAY_H
#define JBS_DISPLAY_H

/*
 * Optional I2C status display (info only). Pins: PIN_DISPLAY_SDA/SCL in jbs_config.h (Nano A4/A5).
 * Always compiled; boot probes I2C and enables UI only when a display answers.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <Arduino.h>
#include "jbs_config.h"

/** Call once after Serial/NRF/CU init. Probes I2C on DISPLAY_I2C_ADDR. */
void displayBegin();

/** True if a display answered on DISPLAY_I2C_ADDR at boot. */
bool displayIsConnected();

/**
 * Update UI (boot / NRF fault / pair / race). Safe from loop() only — never from ISR.
 * Cheap when unchanged; no I2C during steady race after one dimmed paint.
 */
void displayService(uint32_t nowMs);

/** Always print one boot line: Display present / absent. */
void displayPrintPresence();

/** Extra Serial debug lines (honours DEBUG_MODE / DEBUG_DIGITAL). */
void displayPrintBootDebug();

#endif
