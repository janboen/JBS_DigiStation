#ifndef JBS_DIGITAL_H
#define JBS_DIGITAL_H

/*
 * Carrera Digital: paired NRF handhelds -> CU via Tower IR (sync + Manchester).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include "jbs_config.h"
#include "jbs_state.h"
#include "jbs_carrera_bus.h"
#include "jbs_carrera_sync.h"
#include "jbs_nrf24_v1.0.h"
#include "jbs_display.h"
#include <string.h>

extern bool hasActiveConnection;
extern int nrfSpeed[6];
extern bool nrfButton[6];

/** First pairing -> controller 5, second -> 4, ... sixth -> 0 (max 6 NRF slots). */
static const uint8_t DIGITAL_CONTROLLER_ASSIGN_ORDER[] = {5, 4, 3, 2, 1, 0};
static const uint8_t DIGITAL_CONTROLLER_ASSIGN_COUNT = 6;

static bool gCarreraBusInitialized = false;
static bool gCarreraBusRunning = false;
static bool gCarreraBusEnablePending = false;
static bool gSystemBootComplete = false;

static void carreraBusTryEnablePending() {
    if (!gSystemBootComplete || !gCarreraBusEnablePending) {
        return;
    }
    carreraBusEnable(true);
    gCarreraBusEnablePending = false;
}
static uint8_t gLastDumpGas[6];
static bool gLastDumpSw[6];
static uint8_t gLastDumpFlags[6];
static uint32_t gLastDumpMs = 0;
static uint8_t gThrottleShadow[6];
static bool gSwShadow[6];
static bool gControllerPaired[6];
static bool gControllerLive[6];
static uint8_t gControllerByPipe[6];
/** Pending Carrera controller id (0..5) while SELECT_SLOT_ID pair UI is active; 0xFF = none. */
static uint8_t gSlotSelectPending = 0xFF;
static bool gSlotSelectBlink = false;

enum ControllerDumpFlag : uint8_t {
    DUMP_OFF = 0,
    DUMP_ZERO = 1,
    DUMP_LIVE = 2,
};

static bool carreraDigitalDebugEnabled() {
    return DEBUG_MODE && DEBUG_DIGITAL && !carreraSimModeEnabled() && !cuSpiMonitorActive();
}

static void pushControllerToBus(uint8_t controllerId, uint8_t gas4, bool laneChange, bool live, bool paired, bool transmit);

static const uint16_t SIM_STATUS_MS = 1000;
/** Auto-test: 4 s drive, 3 s stop (min for lights), 1 s SW, repeat. */
static const uint8_t CARRERA_SIM_GAS4 = 2;
static const uint32_t CARRERA_SIM_DRIVE_MS = 4000UL;
static const uint32_t CARRERA_SIM_STOP_MS = 3000UL;
static const uint32_t CARRERA_SIM_SW_MS = 1000UL;
/** NRF: throttle 0 + unchanged SW for this long -> stop bursts (Carrera dongle behaviour). */
static const uint32_t CARRERA_IDLE_TX_STOP_MS = 30000UL;

static uint32_t gSimNextStatusMs = 0;
static uint32_t gNrfIdleSinceMs[6];
/** True after first user throttle/SW; no CU TX until then (prevents auto-programming). */
static bool gNrfUserActive[6];
/** Min. SW duration from first press (CU); no extension after release on long press. */
static const uint32_t CARRERA_SW_MIN_PULSE_MS = 120UL;
static uint32_t gSwMinUntilMs[6];
static bool gLastRawSw[6];

static void resetCarreraSimCycle() {
    gSimNextStatusMs = 0;
}

/** Serial status once per second. */
static bool carreraSimStatusDue(uint32_t nowMs) {
    if (gSimNextStatusMs == 0) {
        gSimNextStatusMs = nowMs + SIM_STATUS_MS;
        return true;
    }
    if ((int32_t)(nowMs - gSimNextStatusMs) < 0) {
        return false;
    }
    gSimNextStatusMs += SIM_STATUS_MS;
    return true;
}

static void getCarreraSimGas(uint8_t controllerId, uint8_t& speed4, bool& buttonPress) {
    (void)controllerId;
    uint32_t phaseMs = CARRERA_SIM_DRIVE_MS + CARRERA_SIM_STOP_MS + CARRERA_SIM_SW_MS;
    uint32_t t = millis() % phaseMs;
    if (t < CARRERA_SIM_DRIVE_MS) {
        speed4 = CARRERA_SIM_GAS4;
        buttonPress = false;
    } else if (t < CARRERA_SIM_DRIVE_MS + CARRERA_SIM_STOP_MS) {
        speed4 = 0;
        buttonPress = false;
    } else {
        speed4 = 0;
        buttonPress = true;
    }
}

static void syncCarreraSimBus() {
    if (carreraSlotScopeTestActive()) {
        for (uint8_t id = 0; id < 6; id++) {
            pushControllerToBus(id, 0, false, true, true, true);
        }
        return;
    }
    for (uint8_t id = 0; id < 6; id++) {
        uint8_t gas4 = 0;
        bool sw = false;
        getCarreraSimGas(id, gas4, sw);
        pushControllerToBus(id, gas4, sw, true, true, true);
    }
}

static void primeCarreraBusTransmitMasks() {
    if (carreraSimModeEnabled()) {
        syncCarreraSimBus();
    }
    /* NRF/production: first frame from processDigitalLanes — nothing to pre-clear. */
}

static void printCarreraSimStatus() {
    if (!carreraSimModeActive()) return;

    for (uint8_t id = 0; id < 6; id++) {
        uint8_t gas4 = 0;
        bool sw = false;
        getCarreraSimGas(id, gas4, sw);
        Serial.print(F("R"));
        Serial.print(id);
        Serial.print(F(": g"));
        Serial.print(gas4);
        Serial.print(sw ? F(" SW1") : F(" SW0"));
        if (id < 5) {
            Serial.print(F("; "));
        }
    }
    Serial.println();
}

static bool gSimDebugSaved = false;
static bool gSaveDebugDigital = false;
static bool gSaveDebugNrf = false;
static bool gSaveDebugButton = false;
static bool gHideNrfSaved = false;

static void ensureCarreraBusInit() {
    if (gCarreraBusInitialized) return;
    pinMode(PIN_CARRERA_DATA_IN, INPUT);
    carreraBusBegin(PIN_CARRERA_DATA_OUT);
    gCarreraBusInitialized = true;
}

static bool controllerIdAlreadyAssigned(uint8_t controllerId) {
    for (uint8_t p = 0; p < MAX_NRF_SLOTS; p++) {
        if (gControllerByPipe[p] == controllerId) return true;
    }
    return false;
}

static int8_t digitalFirstFreeCarreraId() {
    for (uint8_t i = 0; i < DIGITAL_CONTROLLER_ASSIGN_COUNT; i++) {
        uint8_t candidate = DIGITAL_CONTROLLER_ASSIGN_ORDER[i];
        if (!controllerIdAlreadyAssigned(candidate)) {
            return (int8_t)candidate;
        }
    }
    return -1;
}

bool slotSelectFeatureActive() {
    return SELECT_SLOT_ID && displayIsConnected();
}

void slotSelectClear() {
    gSlotSelectPending = 0xFF;
    gSlotSelectBlink = false;
}

void slotSelectOnWindowOpened() {
    if (!slotSelectFeatureActive()) {
        slotSelectClear();
        return;
    }
    int8_t id = digitalFirstFreeCarreraId();
    gSlotSelectPending = (id >= 0) ? (uint8_t)id : 0xFF;
    gSlotSelectBlink = false;
}

void slotSelectOnExtraPress() {
    if (!slotSelectFeatureActive()) {
        return;
    }
    if (gSlotSelectPending >= 6) {
        int8_t id = digitalFirstFreeCarreraId();
        gSlotSelectPending = (id >= 0) ? (uint8_t)id : 0xFF;
    }
    if (!gSlotSelectBlink) {
        gSlotSelectBlink = (gSlotSelectPending < 6);
        return;
    }
    if (gSlotSelectPending >= 6) {
        return;
    }
    // Display order: 6 → 5 → … → 1 → 6 (internal ids 5 → 4 → … → 0 → 5)
    for (uint8_t step = 1; step <= 6; step++) {
        uint8_t cand = (uint8_t)((gSlotSelectPending + 6 - step) % 6);
        if (!controllerIdAlreadyAssigned(cand)) {
            gSlotSelectPending = cand;
            return;
        }
    }
}

bool slotSelectBlinkActive() {
    return slotSelectFeatureActive() && gSlotSelectBlink && gSlotSelectPending < 6;
}

int8_t slotSelectPendingCarreraId() {
    if (!slotSelectFeatureActive() || gSlotSelectPending >= 6) {
        return -1;
    }
    return (int8_t)gSlotSelectPending;
}

static void clearDigitalControllerAssignments() {
    for (uint8_t p = 0; p < MAX_NRF_SLOTS; p++) {
        gControllerByPipe[p] = 0xFF;
    }
    for (uint8_t id = 0; id < 6; id++) {
        gControllerPaired[id] = false;
        gNrfIdleSinceMs[id] = 0;
        gNrfUserActive[id] = false;
        gSwMinUntilMs[id] = 0;
        gLastRawSw[id] = false;
    }
    slotSelectClear();
}

/** Fixed controller id per pipe while handset stays paired (after successful CONNECT_ACK). */
static void updateDigitalControllerAssignments() {
    for (uint8_t pipe = 0; pipe < MAX_NRF_SLOTS; pipe++) {
        if (controllerSlots[pipe].controllerId == 0) {
            gControllerByPipe[pipe] = 0xFF;
            continue;
        }
        if (!controllerSlots[pipe].connected) {
            continue;
        }
        if (gControllerByPipe[pipe] != 0xFF) continue;

        uint8_t assigned = 0xFF;
        if (slotSelectFeatureActive() && gSlotSelectPending < 6 &&
            !controllerIdAlreadyAssigned(gSlotSelectPending)) {
            assigned = gSlotSelectPending;
        } else {
            for (uint8_t i = 0; i < DIGITAL_CONTROLLER_ASSIGN_COUNT; i++) {
                uint8_t candidate = DIGITAL_CONTROLLER_ASSIGN_ORDER[i];
                if (!controllerIdAlreadyAssigned(candidate)) {
                    assigned = candidate;
                    break;
                }
            }
        }
        if (assigned == 0xFF) {
            continue;
        }
        gControllerByPipe[pipe] = assigned;
        if (DEBUG_DIGITAL) {
            Serial.print(F("DIG controller "));
            Serial.print(assigned);
            Serial.print(F(" <- NRF pipe "));
            Serial.println(pipe);
        }
        if (slotSelectFeatureActive()) {
            int8_t nextId = digitalFirstFreeCarreraId();
            gSlotSelectPending = (nextId >= 0) ? (uint8_t)nextId : 0xFF;
            gSlotSelectBlink = false;
        }
    }

    for (uint8_t id = 0; id < 6; id++) {
        gControllerPaired[id] = false;
    }
    for (uint8_t p = 0; p < MAX_NRF_SLOTS; p++) {
        uint8_t rid = gControllerByPipe[p];
        if (rid < 6) gControllerPaired[rid] = true;
    }
}

static int8_t pipeForController(uint8_t controllerId) {
    for (uint8_t p = 0; p < MAX_NRF_SLOTS; p++) {
        if (gControllerByPipe[p] == controllerId) return (int8_t)p;
    }
    return -1;
}

static bool pipeLinkRecent(uint8_t pipe, uint32_t now) {
    if (pipe >= MAX_NRF_SLOTS) return false;
    if (controllerSlots[pipe].controllerId == 0) return false;
    if (controllerSlots[pipe].lastSeenMs == 0) return false;
    return (now - controllerSlots[pipe].lastSeenMs) <= NRF_TIMEOUT_MS;
}

static void printBitRow(const uint8_t bits[8]) {
    for (uint8_t i = 0; i < 8; i++) {
        Serial.print(bits[i] ? '1' : '0');
    }
}

static void debugDumpCuIrFrame() {
    if (!carreraDigitalDebugEnabled()) return;

    bool changed = false;
    for (uint8_t id = 0; id < 6; id++) {
        uint8_t flags = gControllerPaired[id] ? (gControllerLive[id] ? DUMP_LIVE : DUMP_ZERO) : DUMP_OFF;
        if (gThrottleShadow[id] != gLastDumpGas[id] ||
            gSwShadow[id] != gLastDumpSw[id] ||
            flags != gLastDumpFlags[id]) {
            changed = true;
            break;
        }
    }
    if (!changed) {
        return;
    }

    uint32_t now = millis();
    if (now == gLastDumpMs) {
        return;
    }
    gLastDumpMs = now;

    Serial.print(F("DIG CU"));
    Serial.print(carreraBusIsEnabled() ? F(" TX") : F(" txOFF"));
    Serial.print(hasActiveConnection ? F(" link") : F(" --"));
    Serial.print(F(" ["));

    bool first = true;
    for (uint8_t id = 0; id < 6; id++) {
        uint8_t flags = gControllerPaired[id] ? (gControllerLive[id] ? DUMP_LIVE : DUMP_ZERO) : DUMP_OFF;
        if (flags == DUMP_OFF) {
            continue;
        }

        uint8_t gas = gThrottleShadow[id];
        bool sw = gSwShadow[id];
        uint8_t logical[8];
        carreraBusGetControllerBits(id, gas, sw, logical);

        if (!first) Serial.print(' ');
        first = false;
        Serial.print(id);
        Serial.print(flags == DUMP_LIVE ? F(":L") : F(":Z"));
        Serial.print(F(" g"));
        if (gas < 10) Serial.print('0');
        Serial.print(gas);
        Serial.print(sw ? F(" SW1") : F(" SW0"));
        Serial.print(' ');
        printBitRow(logical);
    }
    if (first) Serial.print(F("-"));
    Serial.println(F("]"));

    for (uint8_t id = 0; id < 6; id++) {
        uint8_t flags = gControllerPaired[id] ? (gControllerLive[id] ? DUMP_LIVE : DUMP_ZERO) : DUMP_OFF;
        gLastDumpGas[id] = gThrottleShadow[id];
        gLastDumpSw[id] = gSwShadow[id];
        gLastDumpFlags[id] = flags;
    }
}

static void pushControllerToBus(uint8_t controllerId, uint8_t gas4, bool laneChange, bool live, bool paired, bool transmit) {
    carreraBusSetController(controllerId, gas4, laneChange);
    carreraBusSetControllerTransmit(controllerId, transmit);
    gThrottleShadow[controllerId] = gas4;
    gSwShadow[controllerId] = laneChange;
    gControllerLive[controllerId] = live;
    gControllerPaired[controllerId] = paired;
}

static bool nrfControllerTransmitAllowed(uint8_t id, uint8_t gas4, bool sw, bool paired, bool linkRecent,
                                     uint32_t now) {
    if (!paired || !linkRecent) {
        if (!paired) {
            gNrfIdleSinceMs[id] = 0;
            gNrfUserActive[id] = false;
            gSwMinUntilMs[id] = 0;
            gLastRawSw[id] = false;
        }
        return false;
    }
    if (gas4 != 0 || sw) {
        gNrfIdleSinceMs[id] = now;
        gNrfUserActive[id] = true;
        return true;
    }
    if (!gNrfUserActive[id]) {
        return false;
    }
    if ((now - gNrfIdleSinceMs[id]) >= CARRERA_IDLE_TX_STOP_MS) {
        gNrfUserActive[id] = false;
        gSwMinUntilMs[id] = 0;
        gLastRawSw[id] = false;
        return false;
    }
    return true;
}

/** ~6% deadband on NRF PWM — suppresses trigger noise without touch. */
static uint8_t nrfSpeedToGas4(int speed255) {
    if (speed255 <= 15) {
        return 0;
    }
    return (uint8_t)map(speed255, 0, 255, 0, 15);
}

static void syncDigitalBus() {
    updateDigitalControllerAssignments();

    uint32_t now = millis();
    for (uint8_t id = 0; id < 6; id++) {
        int8_t pipe = pipeForController(id);
        bool paired = (pipe >= 0);
        bool linkRecent = paired && pipeLinkRecent((uint8_t)pipe, now);
        bool live = linkRecent && nrfSlotHasConnectedController((uint8_t)pipe);
        uint8_t gas4 = 0;
        bool swCu = false;

        if (linkRecent) {
            gas4 = nrfSpeedToGas4(nrfSpeed[pipe]);
            bool swRaw = nrfButton[pipe];
            if (swRaw) {
                if (!gLastRawSw[id]) {
                    gSwMinUntilMs[id] = now + CARRERA_SW_MIN_PULSE_MS;
                    gNrfIdleSinceMs[id] = now;
                    gNrfUserActive[id] = true;
                }
            }
            gLastRawSw[id] = swRaw;
            swCu = swRaw ||
                   (gSwMinUntilMs[id] != 0 && (int32_t)(now - gSwMinUntilMs[id]) < 0);
            if (!swCu) {
                gSwMinUntilMs[id] = 0;
            }
        } else {
            gLastRawSw[id] = false;
            gSwMinUntilMs[id] = 0;
        }

        bool transmit = nrfControllerTransmitAllowed(id, gas4, swCu, paired, linkRecent, now);
        pushControllerToBus(id, gas4, swCu, live, paired, transmit);
    }
}

void startDigitalOutput() {
    ensureCarreraBusInit();
    if (!gCarreraBusRunning) {
        if (cuSpiMonitorActive()) {
            carreraTowerSyncMonitorBegin();
        } else {
            primeCarreraBusTransmitMasks();
            carreraBusCommitSnapshot();
            gCarreraBusEnablePending = true;
            carreraBusTryEnablePending();
        }
        gCarreraBusRunning = true;
    }
}

/** Boot line: CU TX mode (always printed once from setup). */
void printCuTxModeStatus() {
    Serial.print(F("DIG CU: Tower IR — "));
    if (carreraAckOnlyActive()) {
        Serial.println(F("ack-only (192us)"));
    } else if (carreraTickTestActive()) {
        Serial.println(F("tick-test (NRF pairing OK)"));
    } else if (carreraSimModeEnabled()) {
        Serial.println(F("CARRERA_SIM"));
    } else {
        Serial.println(F("Tower 2026 Manchester"));
    }
}

/** Call once at end of setup() — Timer1 ISR starts only after this. */
void carreraBusCompleteBoot() {
    gSystemBootComplete = true;
    carreraBusTryEnablePending();
}

/** After CONNECT_ACK: assign controller; CU update only in production (not during tick/scope test). */
void digitalNotifyNrfConnectAck() {
    updateDigitalControllerAssignments();
    if (carreraTickTestActive() || carreraSlotScopeTestActive()) {
        return;
    }
    syncDigitalBus();
    carreraBusCommitSnapshot();
}

void setupDigitalOutput() {
    ensureCarreraBusInit();
    clearDigitalControllerAssignments();
    for (uint8_t i = 0; i < 6; i++) {
        gThrottleShadow[i] = 0;
        gSwShadow[i] = false;
        gControllerLive[i] = false;
        gLastDumpGas[i] = 0xFF;
        gLastDumpSw[i] = false;
        gLastDumpFlags[i] = DUMP_OFF;
    }
    startDigitalOutput();
}

void processDigitalLanes() {
    if (!gCarreraBusRunning || !gSystemBootComplete) {
        return;
    }

    if (cuSpiMonitorActive()) {
        carreraTowerSyncService();
        return;
    }

    if (carreraSimModeEnabled()) {
        syncCarreraSimBus();
        if (!carreraTickTestActive() && !carreraSlotScopeTestActive() && carreraSimStatusDue(millis())) {
            printCarreraSimStatus();
        }
    } else if (!carreraTickTestActive() && !carreraSlotScopeTestActive()) {
        syncDigitalBus();
        debugDumpCuIrFrame();
    }

    if (!cuSpiMonitorActive() && !carreraBusIsNrfPairingActive() &&
        !carreraTickTestActive() && !carreraSlotScopeTestActive()) {
        carreraBusCommitSnapshot();
    }
    carreraTowerSyncService();
}

void updateCarreraSimDebugSuppression() {
    bool suppress = carreraSimModeActive();
    if (suppress && !gSimDebugSaved) {
        gSaveDebugDigital = DEBUG_DIGITAL;
        gSaveDebugNrf = DEBUG_NRF;
        gSaveDebugButton = DEBUG_BUTTON;
        gHideNrfSaved = HIDE_NRF_IN_DEBUG;
        DEBUG_DIGITAL = false;
        DEBUG_NRF = false;
        DEBUG_BUTTON = false;
        HIDE_NRF_IN_DEBUG = true;
        gSimDebugSaved = true;
    } else if (!suppress && gSimDebugSaved) {
        DEBUG_DIGITAL = gSaveDebugDigital;
        DEBUG_NRF = gSaveDebugNrf;
        DEBUG_BUTTON = gSaveDebugButton;
        HIDE_NRF_IN_DEBUG = gHideNrfSaved;
        gSimDebugSaved = false;
    }
}

void handleCarreraSimSerial() {
    if (!carreraSimModeEnabled()) return;

    static char cmdBuf[12];
    static uint8_t cmdLen = 0;

    while (Serial.available()) {
        char c = (char)Serial.read();
        if (c == '\r' || c == '\n') {
            if (cmdLen == 0) continue;
            cmdBuf[cmdLen] = '\0';
            if (strcmp(cmdBuf, "simstop") == 0) {
                carreraSimRunning = false;
                Serial.println(F("CARRERA_SIM: stopped (simstart to resume)"));
            } else if (strcmp(cmdBuf, "simstart") == 0) {
                resetCarreraSimCycle();
                carreraSimRunning = true;
                Serial.println(F("CARRERA_SIM: started"));
            }
            cmdLen = 0;
        } else if (cmdLen < sizeof(cmdBuf) - 1) {
            cmdBuf[cmdLen++] = c;
        }
    }
}

/** NRF failsafe: stop controller TX; Tower sync keeps running. */
void digitalResetCuOutputs() {
    if (!gCarreraBusInitialized) return;
    if (carreraTickTestActive() || carreraSlotScopeTestActive()) {
        return;
    }
    for (uint8_t id = 0; id < 6; id++) {
        gNrfUserActive[id] = false;
        gSwMinUntilMs[id] = 0;
        gLastRawSw[id] = false;
        gNrfIdleSinceMs[id] = 0;
        pushControllerToBus(id, 0, false, false, false, false);
    }
    carreraBusCommitSnapshot();
}

static bool digitalCuSyncLinkFault() {
    if (!gCarreraBusRunning || !carreraBusIsEnabled()) {
        return false;
    }
    return carreraTowerSyncLinkFault();
}

void updateModeLed(uint32_t now) {
    if (digitalCuSyncLinkFault()) {
        digitalWrite(PIN_MODE_LED, ((now / 300) % 2) ? HIGH : LOW);
        return;
    }
    digitalWrite(PIN_MODE_LED, HIGH);
}

/** occupiedCarrera1to6[0] = Carrera ID 1 … [5] = Carrera ID 6. */
void digitalFillCarreraOccupied(bool occupiedCarrera1to6[6]) {
    for (uint8_t i = 0; i < 6; i++) {
        occupiedCarrera1to6[i] = gControllerPaired[i];
    }
}

#endif
