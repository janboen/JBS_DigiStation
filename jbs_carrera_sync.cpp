/*
 * Tower CU sync (D2 / INT0 on Nano, active-low double burst, ~75 ms cycle).
 * F1 (start of sync pulse, falling edge) = frame tick 0.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include "jbs_carrera_sync.h"
#include "jbs_config.h"
#include "jbs_state.h"
#include "jbs_debug_config.h"
#include "jbs_carrera_bus.h"
#include <Arduino.h>

/** Filter F3 (2nd pulse of double burst ~2.5 ms). Real frames ~75 ms pass through. */
static const uint32_t SYNC_BURST_LOCKOUT_US = 35000UL;
/** No sync for > ~225 ms (3x frame) -> TX idle until next F1. */
static const uint32_t SYNC_TX_STOP_US = 225000UL;
static const uint32_t SYNC_LOST_US = 2000000UL;
static const uint32_t SYNC_LOST_MS = 2000;

static bool gMonitorOnly = false;
static bool gDriveActive = false;
static bool gSyncIntAttached = false;
static volatile uint32_t gLastSyncUs = 0;
static volatile uint32_t gLastF1Us = 0;

static uint32_t gDriveBeginMs = 0;
static uint32_t gLastSyncMs = 0;
static uint32_t gMonitorBeginMs = 0;
static uint32_t gFrameCount = 0;
static uint32_t gLastReportMs = 0;
static volatile uint32_t gDriveFrameCount = 0;
static uint32_t gServiceLastDriveFrames = 0;
static bool gSyncLostAnnounced = false;
static bool gSyncTxStopped = false;

static uint32_t readLastSyncUs() {
    uint32_t v;
    noInterrupts();
    v = gLastSyncUs;
    interrupts();
    return v;
}

static uint32_t takeDriveFrameCount() {
    uint32_t v;
    noInterrupts();
    v = gDriveFrameCount;
    gDriveFrameCount = 0;
    interrupts();
    return v;
}

static inline bool syncLostLong() {
    if (!gDriveActive) {
        return false;
    }
    uint32_t last = readLastSyncUs();
    if (last != 0) {
        return (uint32_t)(micros() - last) >= SYNC_LOST_US;
    }
    if (gDriveBeginMs == 0) {
        return false;
    }
    return (millis() - gDriveBeginMs) >= SYNC_LOST_MS;
}

static void onSyncF1(uint32_t nowUs) {
    if (gLastF1Us != 0) {
        uint32_t gap = (uint32_t)(nowUs - gLastF1Us);
        if (gap < SYNC_BURST_LOCKOUT_US) {
            return;
        }
    }

    /* Valid F1: D4 LOW + stop timer first — before bookkeeping or frame reset. */
    if (gDriveActive) {
        if (carreraAckOnlyActive() || carreraBusIsNrfPairingActive()) {
            gLastF1Us = nowUs;
            gLastSyncUs = nowUs;
            carreraBusSyncAckOnly();
            gDriveFrameCount++;
            return;
        }
        carreraBusSyncF1Begin();
    }

    gLastF1Us = nowUs;
    gLastSyncUs = nowUs;
    gDriveFrameCount++;
    carreraBusOnSyncFrameIsr();
}

static void onMonitorF1(uint32_t nowUs) {
    if (gLastF1Us != 0) {
        uint32_t gap = (uint32_t)(nowUs - gLastF1Us);
        if (gap < SYNC_BURST_LOCKOUT_US) {
            return;
        }
    }
    gLastF1Us = nowUs;
    gLastSyncMs = millis();
    gFrameCount++;
}

static void syncEdgeIsr() {
    uint32_t nowUs = micros();
    if (gMonitorOnly) {
        onMonitorF1(nowUs);
        return;
    }
    if (gDriveActive) {
        onSyncF1(nowUs);
    }
}

static void attachSyncInterrupt() {
    if (gSyncIntAttached) {
        return;
    }
    pinMode(PIN_CARRERA_DATA_IN, INPUT);
    attachInterrupt(digitalPinToInterrupt(PIN_CARRERA_DATA_IN), syncEdgeIsr, FALLING);
    gSyncIntAttached = true;
}

static void detachSyncInterrupt() {
    if (!gSyncIntAttached) {
        return;
    }
    detachInterrupt(digitalPinToInterrupt(PIN_CARRERA_DATA_IN));
    gSyncIntAttached = false;
}

/** No F1 for > SYNC_TX_STOP_US -> stop TX (loop). */
static void checkSyncTxStop() {
    uint32_t last = readLastSyncUs();
    if (last == 0) {
        return;
    }
    if ((uint32_t)(micros() - last) >= SYNC_TX_STOP_US) {
        if (!gSyncTxStopped) {
            gSyncTxStopped = true;
            noInterrupts();
            carreraBusOnSyncLostIsr();
            interrupts();
        }
    } else {
        gSyncTxStopped = false;
    }
}

void carreraTowerSyncMonitorBegin() {
    carreraBusEnable(false);
    pinMode(PIN_CARRERA_DATA_OUT, INPUT);
    gMonitorOnly = true;
    gDriveActive = false;
    gFrameCount = 0;
    gLastSyncMs = 0;
    gLastSyncUs = 0;
    gLastF1Us = 0;
    gMonitorBeginMs = millis();
    gLastReportMs = gMonitorBeginMs;
    gSyncLostAnnounced = false;
    gSyncTxStopped = false;
    attachSyncInterrupt();
}

void carreraTowerSyncDriveBegin() {
    gMonitorOnly = false;
    gDriveActive = true;
    gLastSyncMs = 0;
    gLastSyncUs = 0;
    gLastF1Us = 0;
    gDriveBeginMs = millis();
    gDriveFrameCount = 0;
    gServiceLastDriveFrames = 0;
    gSyncLostAnnounced = false;
    gSyncTxStopped = false;
    gLastReportMs = millis();
    attachSyncInterrupt();
}

void carreraTowerSyncEnd() {
    detachSyncInterrupt();
    gMonitorOnly = false;
    gDriveActive = false;
    gMonitorBeginMs = 0;
    gDriveBeginMs = 0;
    gLastSyncUs = 0;
    gLastF1Us = 0;
    gSyncLostAnnounced = false;
    gSyncTxStopped = false;
}

bool carreraTowerSyncLinkFault() {
    if (gDriveActive) {
        return syncLostLong();
    }
    if (!gMonitorOnly || gMonitorBeginMs == 0) {
        return false;
    }
    uint32_t now = millis();
    uint32_t refMs = (gLastSyncMs == 0) ? gMonitorBeginMs : gLastSyncMs;
    return (now - refMs) > 2000;
}

bool carreraTowerSyncOk() {
    uint32_t last = readLastSyncUs();
    if (last == 0) {
        return false;
    }
    return (uint32_t)(micros() - last) < SYNC_LOST_US;
}

static const uint32_t SYNC_REPORT_MS = 5000;

static void reportDriveSync() {
    if (!gDriveActive || !DEBUG_MODE || carreraTickTestActive() || carreraAckOnlyActive()) {
        return;
    }

    uint32_t now = millis();
    if (now - gLastReportMs < SYNC_REPORT_MS) {
        return;
    }
    gLastReportMs = now;

    uint32_t frames = takeDriveFrameCount();
    if (frames > 0) {
        Serial.println(F("sync ok"));
        gSyncLostAnnounced = false;
    } else if (!gSyncLostAnnounced) {
        gSyncLostAnnounced = true;
        Serial.println(F("sync lost"));
    }
}

static void reportMonitor() {
    if (!gMonitorOnly || !cuSpiMonitorActive()) return;

    uint32_t now = millis();
    if (now - gLastReportMs < SYNC_REPORT_MS) return;
    gLastReportMs = now;

    uint32_t frames = gFrameCount;
    gFrameCount = 0;

    if (frames > 0) {
        Serial.println(F("sync ok"));
    } else {
        Serial.println(F("sync lost"));
    }
}

void carreraTowerSyncService() {
    if (gMonitorOnly) {
        reportMonitor();
        return;
    }

    if (!gDriveActive) return;

    checkSyncTxStop();

    uint32_t framesNow;
    noInterrupts();
    framesNow = gDriveFrameCount;
    interrupts();
    if (framesNow != gServiceLastDriveFrames) {
        gLastSyncMs = millis();
        gServiceLastDriveFrames = framesNow;
    }

    reportDriveSync();
}
