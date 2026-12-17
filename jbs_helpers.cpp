/*
 * JBS Digi Station — shared runtime helpers.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include "jbs_helpers.h"
#include "jbs_config.h"
#include "jbs_debug_config.h"
#include "jbs_display.h"

extern int nrfSpeed[6];
extern void digitalResetCuOutputs();

bool DEBUG_MODE = JBS_CFG_DEBUG_MODE;
bool DEBUG_DIGITAL = JBS_CFG_DEBUG_DIGITAL;
bool DEBUG_SPI_MONITOR = JBS_CFG_DEBUG_SPI_MONITOR;
bool DEBUG_NRF = JBS_CFG_DEBUG_NRF;
bool DEBUG_BUTTON = JBS_CFG_DEBUG_BUTTON;
bool HIDE_NRF_IN_DEBUG = JBS_CFG_HIDE_NRF_IN_DEBUG;
bool carreraSimRunning = JBS_CFG_CARRERA_SIM_RUNNING;

void resetAllOutputsAndSpeeds() {
    for (int i = 0; i < 6; i++) {
        nrfSpeed[i] = 0;
    }
    if (carreraSimModeEnabled()) {
        return;
    }
    digitalResetCuOutputs();
}

static void printBoolLine(const __FlashStringHelper* label, bool on) {
    Serial.print(label);
    Serial.println(on ? F("ON ") : F("OFF"));
}

void printDebugConfig() {
    Serial.println(F("--- DEBUG CONFIG ---"));
    Serial.println(F("trackMode            DIGITAL"));
    printBoolLine(F("DEBUG_MODE           "), DEBUG_MODE);
    printBoolLine(F("DEBUG_DIGITAL        "), DEBUG_DIGITAL);
    printBoolLine(F("DEBUG_SPI_MONITOR    "), DEBUG_SPI_MONITOR);
    printBoolLine(F("DEBUG_NRF            "), DEBUG_NRF);
    printBoolLine(F("DEBUG_BUTTON         "), DEBUG_BUTTON);
    printBoolLine(F("HIDE_NRF_IN_DEBUG    "), HIDE_NRF_IN_DEBUG);
    Serial.print(F("CARRERA_SIM_MODE     "));
    Serial.println(CARRERA_SIM_MODE ? F("ON ") : F("OFF"));
    Serial.print(F("CHANNELS_UNDER_TEST  "));
    Serial.println((int)CHANNELS_UNDER_TEST);
    printBoolLine(F("carreraSimRunning    "), carreraSimRunning);
    Serial.println(F("--- effective (digital) ---"));
    printBoolLine(F("cuSpiMonitorActive   "), cuSpiMonitorActive());
    printBoolLine(F("carreraSimModeEnabled "), carreraSimModeEnabled());
    printBoolLine(F("carreraSimModeActive  "), carreraSimModeActive());
    printBoolLine(F("carreraAckOnlyActive  "), carreraAckOnlyActive());
    printBoolLine(F("carreraTickTestActive "), carreraTickTestActive());
    if (carreraTickTestActive()) {
        Serial.print(F("CARRERA_TICK_PATTERN  0b"));
        for (int8_t b = 7; b >= 0; b--) {
            Serial.print((CARRERA_TICK_PATTERN >> b) & 1);
        }
        Serial.println();
    }
    Serial.println(F("txDataMode           bitmap (ISR=lookup)"));
    Serial.print(F("display connected   "));
    Serial.println(displayIsConnected() ? F("YES") : F("NO "));
    Serial.println(F("--------------------"));
}

void jbsHandleShortPress(uint32_t nowMs, void (*onShortPress)()) {
    static bool lastRawState = HIGH;
    static bool stableState = HIGH;
    static uint32_t lastDebounceMs = 0;
    static uint32_t pressStartMs = 0;
    static bool initialized = false;
    const uint16_t debounceMs = 40;

    if (onShortPress == nullptr) {
        return;
    }

    if (!initialized) {
        lastRawState = HIGH;
        stableState = HIGH;
        initialized = true;
    }

    bool raw = digitalRead(PIN_NRF_CONNECT);
    if (raw != lastRawState) {
        lastRawState = raw;
        lastDebounceMs = nowMs;
    }

    if ((nowMs - lastDebounceMs) > debounceMs && raw != stableState) {
        stableState = raw;
        if (stableState == LOW) {
            pressStartMs = nowMs;
        } else {
            uint32_t pressDuration = nowMs - pressStartMs;
            if (pressDuration > debounceMs && pressDuration < LONG_PRESS_MS) {
                if (DEBUG_BUTTON) {
                    Serial.println(F("ShortPress CONNECT"));
                }
                onShortPress();
            }
        }
    }
}
