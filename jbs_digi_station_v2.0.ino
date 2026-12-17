/*
 * JBS Digi Station — Carrera Digital only (Arduino Nano ATmega328P).
 * See PINOUT.md for hardware and power.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include "jbs_config.h"
#include "jbs_debug_config.h"
#include "jbs_state.h"
#include "jbs_helpers.h"
#include "jbs_version.h"

#include "jbs_nrf24_v1.0.h"
#include "jbs_digital_v1.0.h"
#include "jbs_carrera_bus.h"
#include "jbs_display.h"

const char* LAST_UPDATE_STAMP = JBS_FIRMWARE_STAMP;

void startNrfConnect() {
    nrfConnect = true;
    if (DEBUG_BUTTON) {
        if (nrfHasActiveSession()) {
            Serial.println(F("NRF add-on connect"));
        } else {
            Serial.println(F("NRF connect window"));
        }
    }
}

void triggerDiscoveryVisuals() {
    for (int i = 0; i < 3; i++) {
        digitalWrite(PIN_NRF_LED, HIGH);
        delay(50);
        digitalWrite(PIN_NRF_LED, LOW);
        delay(50);
    }
}

void printBootNrfStatus() {
    Serial.print(F("NRF radio: "));
    if (nrfRadioReady()) {
        Serial.print(F("OK  raceCh="));
        Serial.print(raceChannel);
        Serial.print(F("  pairCh="));
        Serial.println((int)NRF_PAIR_CHANNEL);
    } else {
        Serial.println(F("NOT FOUND (CE/CSN/SPI/3V3)"));
    }
}

static void beginBootLeds() {
    pinMode(PIN_MODE_LED, OUTPUT);
    digitalWrite(PIN_MODE_LED, LOW);
}

static void bootLedBlinkPattern() {
    for (uint8_t i = 0; i < 3; i++) {
        digitalWrite(PIN_MODE_LED, HIGH);
        delay(120);
        digitalWrite(PIN_MODE_LED, LOW);
        delay(120);
    }
}

static void printBootBanner() {
    Serial.println();
    Serial.println(F("=== JBS Digi Station Boot ==="));
    Serial.print(F("Last update: "));
    Serial.println(LAST_UPDATE_STAMP);
}

void setup() {
    Serial.begin(38400);
    delay(300);
    printBootBanner();

    beginBootLeds();
    bootLedBlinkPattern();

    pinMode(PIN_NRF_CONNECT, INPUT_PULLUP);
    updateModeLed(millis());

    setupNRF();
    printBootNrfStatus();
    setupDigitalOutput();
    printCuTxModeStatus();
    displayBegin();
    displayPrintPresence();
    if (DEBUG_MODE) {
        printDebugConfig();
        displayPrintBootDebug();
    }

    if (DEBUG_MODE) {
        Serial.println(F("Mode: DIGITAL"));
        if (cuSpiMonitorActive()) {
            Serial.println(F("DIG: SYNC_MONITOR on D2"));
        } else if (carreraSimModeEnabled()) {
            Serial.println(F("DIG: CARRERA_SIM — simstop/simstart via serial"));
        } else {
            Serial.println(F("DIG: 1st NRF=controller 5, 2nd=4, ..."));
        }
        Serial.println(F("NRF: short CONNECT; CU null during pairing."));
    }

    delay(400);
    digitalWrite(PIN_MODE_LED, HIGH);
    carreraBusCompleteBoot();
}

void loop() {
    uint32_t now = millis();

    handleCarreraSimSerial();
    updateCarreraSimDebugSuppression();

    jbsHandleShortPress(now, startNrfConnect);

    processDigitalLanes();
    carreraBusService();

    handleNrfTraffic();
    updateNrfLed();
    displayService(now);

    updateModeLed(now);
}
