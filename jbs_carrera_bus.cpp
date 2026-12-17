/*
 * CU Data In — Tower IR dongle (Tower 2026).
 *
 * F1 (D2) = frame tick 0. Timer1 @ 25 us: bitmap bit + pin only.
 * Bitmap build: loop (carreraBusService), max 1 slot per call, timer keeps running.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include "jbs_carrera_bus.h"
#include "jbs_config.h"
#include "jbs_state.h"
#include "jbs_carrera_sync.h"
#include <Arduino.h>
#include <avr/interrupt.h>
#include <string.h>

// Dynamic OCR1A based on clock speed (F_CPU) and prescaler 8
// At 16 MHz: (16000000 * 25us / 8000000) - 1 = 50 - 1 = 49
// At 32 MHz: (32000000 * 25us / 8000000) - 1 = 100 - 1 = 99
static const uint16_t OCR1A_FOR_TICK = (uint16_t)((F_CPU / 1000000UL) * 25UL / 8UL - 1UL);
// static const uint16_t OCR1A_FOR_TICK = 49; // Static for 16 MHz boards
static const uint16_t SYNC_ACK_US = 200;
static const uint8_t PREAMBLE_LOW_TICKS = 20;
static const uint8_t PREAMBLE_HIGH_TICKS = 30;
static const uint8_t PREAMBLE_TICKS = (uint8_t)(PREAMBLE_LOW_TICKS + PREAMBLE_HIGH_TICKS);
static const uint8_t MANCHESTER_HALF_TICKS = 10;
static const uint8_t DATA_BITS = 8;
static const uint16_t BURST_TICKS = (uint16_t)(PREAMBLE_TICKS + (uint16_t)DATA_BITS * 20u);
static const uint16_t FRAME_TICKS_NOMINAL = 3000;  /* 75 ms @ 25 us; then HIGH until F1 */
static const uint16_t FRAME_BITMAP_BYTES = (uint16_t)((FRAME_TICKS_NOMINAL + 7u) / 8u);

static_assert(PREAMBLE_TICKS == 50u, "preamble 1.25 ms");
static_assert(BURST_TICKS == 210u, "burst 5.25 ms");

/** Slot start ticks @ 25 us from F1 (Tower 2026). */
static const uint16_t SLOT_START[6] = {600, 1220, 1820, 2420, 920, 1520};

/** Tick-test: patch in physical slot order (not controller id 0..5). */
static const uint8_t TICK_TEST_PATCH_ORDER[6] = {0, 4, 1, 5, 2, 3};

struct TxSnapshot {
    uint8_t throttle[6];
    uint8_t laneChange[6];
    uint8_t transmitMask[6];
};

static TxSnapshot gSnapshot[2];
static volatile uint8_t gReadSnapshot = 0;
static uint8_t gWriteSnapshot = 1;
static TxSnapshot gLastBuiltSnap;

static volatile uint8_t gPin = 0xFF;
static volatile bool gEnabled = false;

static volatile bool gFrameSynced = false;
static volatile uint16_t gFrameTick = 0;

static uint8_t gFrameLineBits[FRAME_BITMAP_BYTES];
static bool gSlotDirty[6];
static bool gRebuildIdle = true;
static bool gNrfPairingActive = false;
static volatile bool gF1TickTestDirty = false;

static volatile uint8_t* gOutPortReg = nullptr;
static uint8_t gOutPortMask = 0;
static bool gLastOutHigh = true;

// --- Pin / timer -----------------------------------------------------------

static void setLineFast(bool high) {
    if (high == gLastOutHigh || gOutPortReg == nullptr) {
        return;
    }
    gLastOutHigh = high;
    if (high) {
        *gOutPortReg |= gOutPortMask;
    } else {
        *gOutPortReg &= ~gOutPortMask;
    }
}

static void setLineIdle() {
    setLineFast(true);
}

static void forceLineLow() {
    if (gOutPortReg == nullptr) {
        return;
    }
    *gOutPortReg &= ~gOutPortMask;
    gLastOutHigh = false;
}

static void timer1Stop() {
    TIMSK1 &= ~(1 << OCIE1A);
    TCCR1A = 0;
    TCCR1B = 0;
}

static void timer1Start25us() {
    TCCR1A = 0;
    TCCR1B = (uint8_t)((1 << WGM12) | (1 << CS11));
    OCR1A = OCR1A_FOR_TICK;
    TCNT1 = 0;
    TIMSK1 = (uint8_t)(1 << OCIE1A);
}

static uint16_t readFrameTick() {
    uint16_t t1;
    uint16_t t2;
    do {
        t1 = gFrameTick;
        t2 = gFrameTick;
    } while (t1 != t2);
    return t1;
}

// --- Bitmap ----------------------------------------------------------------

static void frameBitmapIdleWithSyncAck() {
    memset(gFrameLineBits, 0xFF, FRAME_BITMAP_BYTES);
    gFrameLineBits[0] = 0x00;
}

static void frameBitmapWriteLevel(uint16_t absTick, bool high) {
    if (absTick >= FRAME_TICKS_NOMINAL) {
        return;
    }
    uint16_t byteIdx = absTick >> 3;
    uint8_t bitMask = (uint8_t)(1u << (absTick & 7u));
    if (high) {
        gFrameLineBits[byteIdx] |= bitMask;
    } else {
        gFrameLineBits[byteIdx] &= (uint8_t)~bitMask;
    }
}

static void frameBitmapClearSlot(uint8_t controllerId) {
    uint16_t abs = SLOT_START[controllerId];
    for (uint16_t r = 0; r < BURST_TICKS; r++) {
        frameBitmapWriteLevel((uint16_t)(abs + r), true);
    }
}

static void frameBitmapWriteSlotBurst(uint8_t controllerId, const uint8_t logicalBits[8]) {
    uint16_t abs = SLOT_START[controllerId];

    for (uint8_t t = 0; t < PREAMBLE_LOW_TICKS; t++) {
        frameBitmapWriteLevel(abs++, false);
    }
    for (uint8_t t = 0; t < PREAMBLE_HIGH_TICKS; t++) {
        frameBitmapWriteLevel(abs++, true);
    }

    for (uint8_t bit = 0; bit < DATA_BITS; bit++) {
        bool wireOne = logicalBits[bit] != 0u;
        bool level = !wireOne;
        for (uint8_t t = 0; t < MANCHESTER_HALF_TICKS; t++) {
            frameBitmapWriteLevel(abs++, level);
        }
        level = wireOne;
        for (uint8_t t = 0; t < MANCHESTER_HALF_TICKS; t++) {
            frameBitmapWriteLevel(abs++, level);
        }
    }
}

static inline bool lineHighFromBitmap(uint16_t tick) {
    if (tick >= FRAME_TICKS_NOMINAL) {
        return true;
    }
    uint8_t bits = gFrameLineBits[tick >> 3];
    return ((bits >> (tick & 7u)) & 1u) != 0u;
}

/** Safe to patch bitmap: slot has not started yet in this frame. */
static bool slotPatchSafe(uint8_t controllerId, uint16_t tick) {
    return !gFrameSynced || tick < SLOT_START[controllerId];
}

/** Idle window before first slot (after sync-ack). */
static bool inPreSlotIdle(uint16_t tick) {
    return !gFrameSynced || (tick >= 8u && tick < SLOT_START[0]);
}

/** Bitmap rebuild: early idle only (ISR does not read slot bytes here yet). */
static bool inBitmapRebuildIdle(uint16_t tick) {
    return !gFrameSynced || (tick >= 8u && tick < 32u);
}

// --- Snapshot / slots ------------------------------------------------------

static const TxSnapshot& activeSnapshot() {
    return gSnapshot[gReadSnapshot];
}

static void fillControllerBits(uint8_t controllerId, uint8_t throttle4, bool laneChange,
                           uint8_t logicalBits[8]) {
    uint8_t base = (controllerId >= 4) ? (uint8_t)(controllerId - 4) : controllerId;
    logicalBits[0] = (uint8_t)((base >> 1) & 1u);
    logicalBits[1] = (uint8_t)(base & 1u);
    logicalBits[2] = (uint8_t)((throttle4 >> 3) & 1u);
    logicalBits[3] = (uint8_t)((throttle4 >> 2) & 1u);
    logicalBits[4] = (uint8_t)((throttle4 >> 1) & 1u);
    logicalBits[5] = (uint8_t)(throttle4 & 1u);
    logicalBits[6] = laneChange ? 1u : 0u;
    logicalBits[7] = (controllerId >= 4) ? 1u : 0u;
}

static void fillSlotLogicalBits(uint8_t controllerId, const TxSnapshot& snap, uint8_t logicalBits[8]) {
    if (carreraTickTestActive()) {
        uint8_t pat = CARRERA_TICK_PATTERN;
        for (uint8_t i = 0; i < 8; i++) {
            logicalBits[i] = (uint8_t)((pat >> i) & 1u);
        }
        (void)controllerId;
        return;
    }
    fillControllerBits(controllerId, (uint8_t)(snap.throttle[controllerId] & 0x0Fu),
                   (snap.laneChange[controllerId] & 1u) != 0, logicalBits);
}

static bool slotTransmits(const TxSnapshot& snap, uint8_t controllerId) {
    if (carreraTickTestActive() || carreraSlotScopeTestActive()) {
        return true;
    }
    return snap.transmitMask[controllerId] != 0u;
}

static bool controllerChanged(uint8_t id, const TxSnapshot& prev, const TxSnapshot& snap) {
    if (prev.transmitMask[id] != snap.transmitMask[id]) {
        return true;
    }
    if (!slotTransmits(prev, id) && !slotTransmits(snap, id)) {
        return false;
    }
    return prev.throttle[id] != snap.throttle[id] ||
           prev.laneChange[id] != snap.laneChange[id];
}

static void markSlotsDirtyFromSnapshot(const TxSnapshot& snap) {
    if (carreraTickTestActive()) {
        for (uint8_t i = 0; i < 6; i++) {
            gSlotDirty[i] = true;
        }
        return;
    }
    for (uint8_t i = 0; i < 6; i++) {
        if (controllerChanged(i, gLastBuiltSnap, snap)) {
            gSlotDirty[i] = true;
        }
    }
}

static void markActiveSlotsDirty() {
    const TxSnapshot& snap = activeSnapshot();
    for (uint8_t i = 0; i < 6; i++) {
        bool need = (snap.transmitMask[i] != 0u) || (gLastBuiltSnap.transmitMask[i] != 0u);
        if (carreraTickTestActive()) {
            need = true;
        }
        gSlotDirty[i] = need;
    }
}

static void patchSlot(uint8_t controllerId, const TxSnapshot& snap) {
    if (slotTransmits(snap, controllerId)) {
        uint8_t logicalBits[8];
        fillSlotLogicalBits(controllerId, snap, logicalBits);
        frameBitmapWriteSlotBurst(controllerId, logicalBits);
    } else {
        frameBitmapClearSlot(controllerId);
    }
    gLastBuiltSnap.throttle[controllerId] = snap.throttle[controllerId];
    gLastBuiltSnap.laneChange[controllerId] = snap.laneChange[controllerId];
    gLastBuiltSnap.transmitMask[controllerId] = snap.transmitMask[controllerId];
    gSlotDirty[controllerId] = false;
}

static void requestFullRebuild() {
    gRebuildIdle = true;
    markActiveSlotsDirty();
}

// --- F1 / ISR --------------------------------------------------------------

/** ISR must not touch gSlotDirty — flag for loop(). */
static void carreraBusF1DeferredWork() {
    if (!gF1TickTestDirty) {
        return;
    }
    gF1TickTestDirty = false;
    if (!carreraTickTestActive()) {
        return;
    }
    for (uint8_t i = 0; i < 6; i++) {
        gSlotDirty[i] = true;
    }
}

static void syncFrameReset() {
    if (carreraTickTestActive()) {
        gF1TickTestDirty = true;
    }
    gFrameTick = 0;
    gFrameSynced = true;
    TCNT1 = 0;
    timer1Start25us();
}

void carreraBusSyncF1Begin() {
    if (!gEnabled || gPin == 0xFF) {
        return;
    }
    timer1Stop();
    forceLineLow();
    gFrameTick = 0;
    gFrameSynced = false;
}

ISR(TIMER1_COMPA_vect) {
    if (!gEnabled || gPin == 0xFF || !gFrameSynced) {
        return;
    }
    if (gFrameTick >= FRAME_TICKS_NOMINAL) {
        setLineFast(true);
    } else {
        setLineFast(lineHighFromBitmap(gFrameTick));
    }
    gFrameTick++;
}

// --- API -------------------------------------------------------------------

void carreraBusService() {
    if (!gEnabled || gPin == 0xFF || carreraAckOnlyActive() || gNrfPairingActive) {
        return;
    }

    carreraBusF1DeferredWork();

    uint16_t tick = readFrameTick();

    if (gRebuildIdle) {
        if (!inBitmapRebuildIdle(tick)) {
            return;
        }
        frameBitmapIdleWithSyncAck();
        gRebuildIdle = false;
        return;
    }

    if (carreraTickTestActive()) {
        const TxSnapshot& snap = activeSnapshot();
        for (uint8_t n = 0; n < 6; n++) {
            uint8_t id = TICK_TEST_PATCH_ORDER[n];
            if (!gSlotDirty[id] || !slotPatchSafe(id, tick)) {
                continue;
            }
            patchSlot(id, snap);
            return;
        }
        return;
    }

    const TxSnapshot& snap = activeSnapshot();
    for (uint8_t id = 0; id < 6; id++) {
        if (!gSlotDirty[id] || !slotPatchSafe(id, tick)) {
            continue;
        }
        patchSlot(id, snap);
        return;
    }
}

void carreraBusSetNrfPairingActive(bool active) {
    if (active) {
        gNrfPairingActive = true;
        for (uint8_t i = 0; i < 6; i++) {
            gSlotDirty[i] = false;
        }
        gRebuildIdle = false;
        gFrameSynced = false;
        timer1Stop();
        setLineIdle();
        gFrameTick = 0;
        return;
    }
    if (!gNrfPairingActive) {
        return;
    }
    gNrfPairingActive = false;
    gFrameSynced = false;
    timer1Stop();
    gFrameTick = 0;
    requestFullRebuild();
}

bool carreraBusIsNrfPairingActive() {
    return gNrfPairingActive;
}

void carreraBusSyncAckOnly() {
    if (!gEnabled || gPin == 0xFF) {
        return;
    }
    timer1Stop();
    forceLineLow();
    delayMicroseconds(SYNC_ACK_US);
    setLineIdle();
}

void carreraBusBegin(uint8_t dataPin) {
    gPin = dataPin;
    pinMode(gPin, OUTPUT);
    digitalWrite(gPin, HIGH);
    gOutPortReg = portOutputRegister(digitalPinToPort(gPin));
    gOutPortMask = digitalPinToBitMask(gPin);
    gLastOutHigh = true;

    memset(&gSnapshot[0], 0, sizeof(TxSnapshot));
    memset(&gSnapshot[1], 0, sizeof(TxSnapshot));
    memset(&gLastBuiltSnap, 0, sizeof(TxSnapshot));
    gReadSnapshot = 0;
    gWriteSnapshot = 1;

    frameBitmapIdleWithSyncAck();
    requestFullRebuild();
    gFrameTick = 0;
    gFrameSynced = false;
    timer1Stop();
}

void carreraBusSetController(uint8_t controllerId, uint8_t throttle4bit, bool laneChange) {
    if (controllerId >= 6) {
        return;
    }
    TxSnapshot& w = gSnapshot[gWriteSnapshot];
    w.throttle[controllerId] = (uint8_t)(throttle4bit & 0x0Fu);
    w.laneChange[controllerId] = laneChange ? 1u : 0u;
}

void carreraBusSetControllerTransmit(uint8_t controllerId, bool transmit) {
    if (controllerId >= 6) {
        return;
    }
    gSnapshot[gWriteSnapshot].transmitMask[controllerId] = transmit ? 1u : 0u;
}

void carreraBusCommitSnapshot() {
    if (!gNrfPairingActive && !carreraAckOnlyActive()) {
        markSlotsDirtyFromSnapshot(gSnapshot[gWriteSnapshot]);
    }
    uint8_t newRead = gWriteSnapshot;
    gWriteSnapshot = gReadSnapshot;
    gReadSnapshot = newRead;
}

bool carreraBusIsEnabled() {
    return gEnabled;
}

bool carreraBusIsNrfPollSafe() {
    if (gNrfPairingActive) {
        return true;
    }
    if (!gFrameSynced) {
        return true;
    }
    uint16_t tick = readFrameTick();
    if (tick < 8u) {
        return false;
    }
    return inPreSlotIdle(tick) || tick >= FRAME_TICKS_NOMINAL;
}

void carreraBusGetControllerBits(uint8_t controllerId, uint8_t throttle4bit, bool laneChange,
                             uint8_t logicalBits[8]) {
    fillControllerBits(controllerId, (uint8_t)(throttle4bit & 0x0Fu), laneChange, logicalBits);
}

void carreraBusOnSyncFrameIsr() {
    syncFrameReset();
}

void carreraBusOnSyncLostIsr() {
    if (gEnabled) {
        setLineIdle();
    }
}

void carreraBusEnable(bool enabled) {
    if (gPin == 0xFF) {
        return;
    }
    if (enabled) {
        if (gEnabled) {
            return;
        }
        gFrameTick = 0;
        gFrameSynced = false;
        setLineIdle();
        gEnabled = true;
        timer1Stop();
        carreraTowerSyncDriveBegin();
        if (carreraSlotScopeTestActive()) {
            for (uint8_t id = 0; id < 6; id++) {
                carreraBusSetControllerTransmit(id, true);
            }
            carreraBusCommitSnapshot();
        }
    } else {
        carreraTowerSyncEnd();
        gEnabled = false;
        gFrameSynced = false;
        timer1Stop();
        setLineIdle();
    }
}
