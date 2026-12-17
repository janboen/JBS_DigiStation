#ifndef JBS_NRF24_V1_0_H
#define JBS_NRF24_V1_0_H

/*
 * NRF24L01+ pairing and runtime protocol for JBS Digi Station.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include <RF24.h>
#include "jbs_config.h"
#include "jbs_state.h"
#include "jbs_debug_config.h"

// Slot select (defined in jbs_digital_v1.0.h; used while CONNECT window is open).
bool slotSelectFeatureActive();
void slotSelectOnWindowOpened();
void slotSelectOnExtraPress();
void slotSelectClear();

// PIN_NRF_LED, PIN_NRF_CONNECT, PIN_CE, PIN_CSN: jbs_config.h

#define NRF_PAIR_CHANNEL 100
#define RF_SPEED RF24_250KBPS
bool NRF_SWITCH_ZERO = true;
const uint32_t CONNECT_TIMEOUT_MS = 30000;       // Max wait for first pairing (not normal session length)
const uint32_t CONNECT_ADDON_WAIT_MS = 2000;     // After each link: +2s for next handheld
const int inputDeltaSteps = 10;

// Lightweight robust protocol opcodes (see NRF_PROTOCOL.md)
#define PKT_CONNECT_REQ     0xA1
#define PKT_CONNECT_OFFER   0xA2
#define PKT_CONNECT_CONFIRM 0xA3
#define PKT_CONNECT_ACK     0xA4
#define PKT_CONNECT_REJECT  0xA5
#define PKT_HEARTBEAT    0xB1

// NRF24 SPI clock. On this LGT8F328P board the radio is not detected when the
// core runs at 32 MHz (F_CPU > 16 MHz), at either 1 MHz or 4 MHz SPI. 32 MHz
// is therefore not usable; select Clock Divider = 2 (16 MHz). The supported
// 16 MHz path keeps the RF24 default (~8 MHz).
#if F_CPU > 16000000UL
static const uint32_t NRF_SPI_SPEED = 4000000UL;  // 32 MHz path: radio not detected, see note
#else
static const uint32_t NRF_SPI_SPEED = RF24_SPI_SPEED;
#endif

RF24 nrf(PIN_CE, PIN_CSN, NRF_SPI_SPEED);
bool gNrfHardwarePresent = false;
bool gNrfBootPresent = false;
bool gNrfCommsError = false;
const uint64_t nrfPipes[6] = { 0xABCDABCD01LL, 0xABCDABCD02LL, 0xABCDABCD03LL, 0xABCDABCD04LL, 0xABCDABCD05LL, 0xABCDABCD06LL };
const uint8_t NRF_DEFAULT_RACE_CHANNEL = 116;
/** Fixed race channel list; boot scan picks first free (preference 116). */
const uint8_t raceChannels[] = {108, 112, 116, 120, 124};
const uint8_t raceChannelCount = sizeof(raceChannels) / sizeof(raceChannels[0]);
const uint8_t NRF_BOOT_SCAN_PASSES = 5;
const uint16_t NRF_BOOT_SCAN_DWELL_MS = 35;
uint8_t currentChannel = NRF_PAIR_CHANNEL;
uint8_t raceChannel = NRF_PAIR_CHANNEL;
bool hasActiveConnection = false;
int nrfSpeed[6] = {0, 0, 0, 0, 0, 0};
bool nrfButton[6] = {false, false, false, false, false, false};
int lastRxSpeed[6] = {-1, -1, -1, -1, -1, -1};
int lastRxRear[6] = {-1, -1, -1, -1, -1, -1};
bool runtimeIgnoredLogged[6] = {false, false, false, false, false, false};
bool nrfConnect = false;
uint8_t sessionNonce = 0;
uint32_t connectWindowStartMs = 0;
uint32_t connectAddonWaitUntilMs = 0;
bool connectWindowAddonMode = false;
bool connectWindowSeenReq = false;
uint32_t disconnectEventWindowStartMs = 0;
uint8_t disconnectEventsInWindow = 0;
uint8_t degradedWindows = 0;
bool nrfUnstable = false;
uint32_t unstableStartMs = 0;
uint8_t addonStableSlots = 0;
uint32_t addonGraceUntilMs = 0;
uint32_t slotRelinkGraceUntilMs[6] = {0, 0, 0, 0, 0, 0};
uint32_t slotDroppedSinceMs[6] = {0, 0, 0, 0, 0, 0};
const uint32_t SLOT_RELINK_GRACE_MS = 8000;

struct ControllerSlot {
    uint8_t controllerId;
    bool connected;
    uint32_t lastSeenMs;
};
ControllerSlot controllerSlots[6];

extern void triggerDiscoveryVisuals();
extern void resetAllOutputsAndSpeeds();
extern void digitalNotifyNrfConnectAck();
extern void carreraBusSetNrfPairingActive(bool active);
extern bool carreraBusIsNrfPollSafe();
extern bool carreraBusIsNrfPairingActive();
bool connectWindowActive();

uint8_t crc8Simple(const uint8_t* data, uint8_t len) {
    uint8_t c = 0;
    for (uint8_t i = 0; i < len; i++) c ^= data[i];
    return c;
}

uint8_t pickAlternateRaceChannel(uint8_t avoidChannel) {
    for (uint8_t i = 0; i < raceChannelCount; i++) {
        if (raceChannels[i] != avoidChannel) return raceChannels[i];
    }
    return NRF_DEFAULT_RACE_CHANNEL;
}

void switchToChannel(uint8_t ch) {
    currentChannel = ch;
    nrf.setChannel(currentChannel);
    if (gNrfHardwarePresent) {
        nrf.startListening();
    }
    if (DEBUG_NRF) {
        Serial.print(F("NRF channel -> "));
        Serial.println(currentChannel);
    }
}

static void nrfEnsurePairChannel() {
    if (!gNrfHardwarePresent) {
        return;
    }
    if (currentChannel != NRF_PAIR_CHANNEL) {
        nrf.stopListening();
        switchToChannel(NRF_PAIR_CHANNEL);
    }
}

/** RF activity on channel (other base / handheld runtime); multiple passes per boot scan. */
static bool nrfChannelSeemsBusy(uint8_t ch) {
    for (uint8_t pass = 0; pass < NRF_BOOT_SCAN_PASSES; pass++) {
        nrf.stopListening();
        switchToChannel(ch);
        nrf.flush_rx();
        nrf.startListening();
        delay(NRF_BOOT_SCAN_DWELL_MS);
        if (nrf.testRPD() || nrf.available()) {
            while (nrf.available()) {
                uint8_t junk[8];
                uint8_t len = nrf.getDynamicPayloadSize();
                if (len == 0 || len > sizeof(junk)) {
                    uint8_t b;
                    nrf.read(&b, 1);
                } else {
                    nrf.read(&junk, len);
                }
            }
            return true;
        }
    }
    return false;
}

/** Boot scan: prefer 116; else first free channel in raceChannels[]. */
uint8_t nrfSelectRaceChannelAtBoot() {
    bool busy[raceChannelCount];
    for (uint8_t i = 0; i < raceChannelCount; i++) {
        busy[i] = nrfChannelSeemsBusy(raceChannels[i]);
        if (DEBUG_NRF) {
            Serial.print(F("NRF boot scan ch="));
            Serial.print(raceChannels[i]);
            Serial.println(busy[i] ? F(" busy") : F(" free"));
        }
    }

    for (uint8_t i = 0; i < raceChannelCount; i++) {
        if (raceChannels[i] == NRF_DEFAULT_RACE_CHANNEL && !busy[i]) {
            return NRF_DEFAULT_RACE_CHANNEL;
        }
    }
    for (uint8_t i = 0; i < raceChannelCount; i++) {
        if (!busy[i]) return raceChannels[i];
    }

    uint8_t fallback = pickAlternateRaceChannel(NRF_DEFAULT_RACE_CHANNEL);
    if (DEBUG_NRF) {
        Serial.print(F("NRF boot scan: all busy -> fallback ch="));
        Serial.println(fallback);
    }
    return fallback;
}

int8_t findSlotByControllerId(uint8_t controllerId) {
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId == controllerId) return (int8_t)i;
    }
    return -1;
}

int8_t firstFreeSlot() {
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId == 0) return (int8_t)i;
    }
    return -1;
}

bool nrfHasActiveSession() {
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId != 0 && controllerSlots[i].connected) return true;
    }
    return false;
}

bool nrfHasSessionMemory() {
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId != 0) return true;
    }
    return false;
}

/** Pending relink still within LED indication window (see IGNORE_DROPPED_NRF_CONNECTION_SEC). */
bool nrfHasLedPendingRelink() {
    uint32_t now = millis();
    uint32_t ledGraceMs = (uint32_t)IGNORE_DROPPED_NRF_CONNECTION_SEC * 1000UL;
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId == 0 || controllerSlots[i].connected) {
            continue;
        }
        if (slotDroppedSinceMs[i] == 0) {
            continue;
        }
        if ((now - slotDroppedSinceMs[i]) < ledGraceMs) {
            return true;
        }
    }
    return false;
}

static void nrfMarkSlotDropped(uint8_t slot) {
    if (slot >= MAX_NRF_SLOTS) {
        return;
    }
    if (slotDroppedSinceMs[slot] == 0) {
        slotDroppedSinceMs[slot] = millis();
    }
}

static void nrfClearSlotDropped(uint8_t slot) {
    if (slot < MAX_NRF_SLOTS) {
        slotDroppedSinceMs[slot] = 0;
    }
}

void nrfMarkSlotRelinkGrace(uint8_t slot) {
    if (slot >= MAX_NRF_SLOTS) return;
    slotRelinkGraceUntilMs[slot] = millis() + SLOT_RELINK_GRACE_MS;
}

void nrfRestoreSlotFromPipe(uint8_t pipeNum, const char* reason) {
    if (pipeNum >= MAX_NRF_SLOTS || controllerSlots[pipeNum].controllerId == 0) return;
    if (controllerSlots[pipeNum].connected) return;
    controllerSlots[pipeNum].connected = true;
    controllerSlots[pipeNum].lastSeenMs = millis();
    nrfClearSlotDropped(pipeNum);
    nrfMarkSlotRelinkGrace(pipeNum);
    hasActiveConnection = true;
    if (DEBUG_NRF && reason) {
        Serial.print(F("NRF session restore "));
        Serial.print(reason);
        Serial.print(F(" pipe="));
        Serial.println(pipeNum);
    }
}

void nrfRefreshAddonProtection() {
    addonStableSlots = 0;
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId != 0 && controllerSlots[i].connected) {
            addonStableSlots |= (uint8_t)(1u << i);
        }
    }
}

void nrfProtectAllSessionPeers() {
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId != 0) {
            addonStableSlots |= (uint8_t)(1u << i);
        }
    }
}

static void nrfZeroCoupledOutputs() {
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId == 0) continue;
        nrfSpeed[i] = 0;
        nrfButton[i] = false;
    }
    /* CU sync (D2) + Timer1 ISR keep running during pairing. */
}

static void nrfWriteToHandheld(uint8_t slot, const void* data, uint8_t len);

static bool nrfReserveSlotForId(uint8_t controllerId, int8_t* outSlot) {
    if (controllerId == 0 || controllerId == 255) return false;
    int8_t slot = findSlotByControllerId(controllerId);
    if (slot >= 0) {
        *outSlot = slot;
        return true;
    }
    slot = firstFreeSlot();
    if (slot < 0) return false;
    controllerSlots[slot].controllerId = controllerId;
    controllerSlots[slot].connected = false;
    *outSlot = slot;
    return true;
}

static void nrfSendConnectReject(uint8_t controllerId) {
    uint8_t rej[3] = { PKT_CONNECT_REJECT, controllerId, 0 };
    rej[2] = crc8Simple(rej, 2);
    nrfWriteToHandheld(0, rej, 3);
    if (DEBUG_NRF) {
        Serial.print(F("NRF CONNECT_REJECT id="));
        Serial.println(controllerId);
    }
}

static void nrfWriteToHandheld(uint8_t slot, const void* data, uint8_t len) {
    if (slot >= MAX_NRF_SLOTS) {
        return;
    }
    nrf.stopListening();
    nrf.openWritingPipe(nrfPipes[slot]);
    for (uint8_t attempt = 0; attempt < 5; attempt++) {
        if (nrf.write(data, len)) {
            break;
        }
        delay(2);
    }
    nrf.openWritingPipe(nrfPipes[0]);
    nrf.startListening();
}

static void nrfSendConnectAck(uint8_t controllerId, uint8_t slot, bool sessionReconnect, bool addOnLink) {
    controllerSlots[slot].controllerId = controllerId;
    controllerSlots[slot].connected = true;
    controllerSlots[slot].lastSeenMs = millis();
    nrfClearSlotDropped(slot);
    nrfMarkSlotRelinkGrace(slot);
    nrfRefreshAddonProtection();
    addonGraceUntilMs = millis() + CONNECT_TIMEOUT_MS;

    uint8_t ack[6] = { PKT_CONNECT_ACK, controllerId, slot, raceChannel, slot, 0 };
    ack[5] = crc8Simple(ack, 5);
    nrfWriteToHandheld(slot, ack, 6);

    hasActiveConnection = true;
    controllerSlots[slot].lastSeenMs = millis();
    digitalWrite(PIN_NRF_LED, HIGH);
    if (DEBUG_NRF) {
        Serial.print(sessionReconnect ? F("NRF CONNECT_ACK(relink) id=") : F("NRF CONNECT_ACK id="));
        Serial.print(controllerId);
        Serial.print(F(" slot="));
        Serial.print(slot);
        Serial.print(F(" ch="));
        Serial.print(raceChannel);
        Serial.println();
    }

    if (connectWindowStartMs != 0) {
        connectAddonWaitUntilMs = millis() + CONNECT_ADDON_WAIT_MS;
        if (DEBUG_NRF) {
            uint8_t linkedCount = 0;
            for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
                if (controllerSlots[i].connected) linkedCount++;
            }
            Serial.print(sessionReconnect ? F("NRF relink (") : F("NRF linked ("));
            Serial.print(linkedCount);
            Serial.print(F(" active) -> 2s wait for #"));
            Serial.println((unsigned)(linkedCount + 1));
        }
    }

    if (gNrfHardwarePresent) {
        switchToChannel(raceChannel);
    }
    if (carreraBusIsNrfPairingActive()) {
        carreraBusSetNrfPairingActive(false);
    }

    digitalNotifyNrfConnectAck();
}

static void nrfPurgeFailedConnectReservations() {
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (controllerSlots[i].controllerId == 0) {
            continue;
        }
        if (controllerSlots[i].connected) {
            continue;
        }
        if (controllerSlots[i].lastSeenMs != 0) {
            continue;
        }
        controllerSlots[i].controllerId = 0;
        slotDroppedSinceMs[i] = 0;
        if (DEBUG_NRF) {
            Serial.print(F("NRF slot purge (no ACK) pipe "));
            Serial.println(i);
        }
    }
}

static void nrfCloseConnectWindow(const __FlashStringHelper* reason) {
    connectWindowStartMs = 0;
    connectAddonWaitUntilMs = 0;
    connectWindowAddonMode = false;
    connectWindowSeenReq = false;
    nrfPurgeFailedConnectReservations();
    if (addonStableSlots != 0) {
        addonGraceUntilMs = millis() + CONNECT_TIMEOUT_MS;
    }
    if (gNrfHardwarePresent) {
        switchToChannel(raceChannel);
    }
    carreraBusSetNrfPairingActive(false);
    slotSelectClear();
    if (DEBUG_NRF && reason) {
        Serial.println(reason);
    }
}

static void nrfOpenConnectWindow(bool addonMode, bool newNonce, const __FlashStringHelper* reason) {
    bool wasActive = connectWindowActive();
    connectWindowStartMs = millis();
    connectAddonWaitUntilMs = 0;
    connectWindowAddonMode = addonMode;
    addonGraceUntilMs = 0;
    if (!wasActive) {
        connectWindowSeenReq = false;
    }
    if (!wasActive || newNonce) {
        sessionNonce = (uint8_t)random(1, 255);
    }
    nrfPurgeFailedConnectReservations();
    if (gNrfHardwarePresent) {
        nrfEnsurePairChannel();
        if (nrfHasSessionMemory()) {
            nrfProtectAllSessionPeers();
        } else {
            addonStableSlots = 0;
        }
        nrfZeroCoupledOutputs();
    } else if (DEBUG_MODE) {
        Serial.println(F("NRF connect: NO RADIO — pairing impossible (check CE/CSN/SPI/3V3)"));
    }
    carreraBusSetNrfPairingActive(true);
    if (DEBUG_NRF && reason) {
        Serial.println(reason);
    }
}

void ensureConnectWindow() {
    if (!nrfConnect) return;
    nrfConnect = false;
    bool wasActive = connectWindowActive();

    if (wasActive && slotSelectFeatureActive()) {
        slotSelectOnExtraPress();
        connectWindowStartMs = millis();
        if (connectAddonWaitUntilMs != 0) {
            connectAddonWaitUntilMs = 0;
        }
        return;
    }

    nrfOpenConnectWindow(nrfHasActiveSession(), !wasActive,
        F("NRF connect window opened (pair ch 100, outputs=0)"));
    if (!wasActive) {
        triggerDiscoveryVisuals();
    }
    slotSelectOnWindowOpened();
}

bool connectWindowActive() {
    if (connectWindowStartMs == 0) return false;

    uint32_t now = millis();

    if (connectAddonWaitUntilMs != 0) {
        if (now >= connectAddonWaitUntilMs) {
            nrfCloseConnectWindow(F("NRF connect window closed (no extra handheld in 2s)"));
            return false;
        }
        return true;
    }

    if (now - connectWindowStartMs > CONNECT_TIMEOUT_MS) {
        nrfCloseConnectWindow(connectWindowAddonMode
            ? F("NRF connect window closed (no extra HH within 30s)")
            : F("NRF connect window closed (no first HH within 30s)"));
        return false;
    }
    return true;
}

static void nrfEnsureRaceChannelWhenIdle() {
    if (connectWindowActive() || carreraBusIsNrfPairingActive()) {
        return;
    }
    if (currentChannel != raceChannel) {
        nrf.stopListening();
        switchToChannel(raceChannel);
    }
}

void recordDisconnectEvent() {
    uint32_t now = millis();
    if (disconnectEventWindowStartMs == 0) disconnectEventWindowStartMs = now;
    if (now - disconnectEventWindowStartMs > CONNECT_TIMEOUT_MS) {
        if (disconnectEventsInWindow >= 3) degradedWindows++;
        else degradedWindows = 0;
        disconnectEventsInWindow = 0;
        disconnectEventWindowStartMs = now;
    }
    disconnectEventsInWindow++;

    if (degradedWindows >= 2) {
        degradedWindows = 0;
        disconnectEventsInWindow = 0;
        nrfUnstable = true;
        unstableStartMs = millis();
        if (NRF_SWITCH_ZERO && !(connectWindowActive() && nrfHasSessionMemory())) {
            resetAllOutputsAndSpeeds();
        }
        if (nrfHasSessionMemory()) {
            switchToChannel(raceChannel);
            if (DEBUG_NRF) Serial.println(F("NRF degraded link -> relink on race channel"));
        } else {
            connectWindowStartMs = millis();
            raceChannel = pickAlternateRaceChannel(raceChannel);
            switchToChannel(raceChannel);
            if (DEBUG_NRF) {
                Serial.print(F("NRF degraded link -> alternate race ch "));
                Serial.println(raceChannel);
            }
        }
    }
}

bool nrfSlotAddonProtected(uint8_t slot, uint32_t now) {
    if (!(addonStableSlots & (uint8_t)(1u << slot))) return false;
    if (connectWindowActive()) return true;
    if (addonGraceUntilMs != 0 && now < addonGraceUntilMs) return true;
    addonStableSlots &= (uint8_t)~(1u << slot);
    return false;
}

void expireNrfSlotTimeouts() {
    uint32_t now = millis();
    if (addonGraceUntilMs != 0 && now >= addonGraceUntilMs) {
        addonGraceUntilMs = 0;
        addonStableSlots = 0;
    }

    bool anyConnected = false;
    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        if (!controllerSlots[i].connected) continue;

        if (slotRelinkGraceUntilMs[i] != 0 && now >= slotRelinkGraceUntilMs[i]) {
            slotRelinkGraceUntilMs[i] = 0;
        }

        bool stale = controllerSlots[i].lastSeenMs == 0 ||
                     (now - controllerSlots[i].lastSeenMs) > NRF_TIMEOUT_MS;
        if (stale) {
            nrfSpeed[i] = 0;
            nrfButton[i] = false;
            bool holdSession = connectWindowActive() ||
                               nrfSlotAddonProtected(i, now) ||
                               (slotRelinkGraceUntilMs[i] != 0 && now < slotRelinkGraceUntilMs[i]);
            if (!holdSession) {
                controllerSlots[i].connected = false;
                nrfMarkSlotDropped(i);
                nrfMarkSlotRelinkGrace(i);
                if (DEBUG_NRF) {
                    Serial.print(F("NRF slot timeout pipe "));
                    Serial.println(i);
                }
                continue;
            }
        }

        if (nrfSlotAddonProtected(i, now)) {
            anyConnected = true;
            continue;
        }
        if (connectWindowActive() && controllerSlots[i].controllerId != 0) {
            anyConnected = true;
            continue;
        }
        if (slotRelinkGraceUntilMs[i] != 0 && now < slotRelinkGraceUntilMs[i]) {
            anyConnected = true;
            continue;
        }
        anyConnected = true;
    }

    if (hasActiveConnection && !anyConnected) {
        hasActiveConnection = false;
        recordDisconnectEvent();
        if (NRF_SWITCH_ZERO) {
            resetAllOutputsAndSpeeds();
        }
        if (DEBUG_NRF) Serial.println(F("NRF all slots timed out"));
    } else {
        hasActiveConnection = anyConnected;
    }
}

/** Asymmetric blink: visible without Serial (no radio / no link). */
static void nrfLedFaultBlink(uint32_t nowMs) {
    // 400 ms on, 200 ms off (period 600 ms) — distinct from pair 250 ms / restore 120 ms.
    digitalWrite(PIN_NRF_LED, ((nowMs % 600u) < 400u) ? HIGH : LOW);
}

void updateNrfLed() {
    uint32_t now = millis();
    bool restoring = nrfUnstable || nrfHasLedPendingRelink();

    if (nrfUnstable && (now - unstableStartMs) > 3000) {
        nrfUnstable = false;
        restoring = nrfHasLedPendingRelink();
    }

    if (!gNrfHardwarePresent || gNrfCommsError) {
        nrfLedFaultBlink(now);
        return;
    }
    if (connectWindowActive()) {
        digitalWrite(PIN_NRF_LED, ((now / 250) % 2) ? HIGH : LOW);
        return;
    }
    if (restoring) {
        digitalWrite(PIN_NRF_LED, ((now / 120) % 2) ? HIGH : LOW);
        return;
    }
    if (hasActiveConnection) {
        digitalWrite(PIN_NRF_LED, HIGH);
        return;
    }
    digitalWrite(PIN_NRF_LED, LOW);
}

void setupNRF() {
    pinMode(PIN_NRF_LED, OUTPUT);
    digitalWrite(PIN_NRF_LED, LOW);

    pinMode(PIN_CE, OUTPUT);
    pinMode(PIN_CSN, OUTPUT);
    digitalWrite(PIN_CSN, HIGH);

    gNrfHardwarePresent = false;
    gNrfBootPresent = false;
    gNrfCommsError = false;
    for (uint8_t attempt = 0; attempt < 3; attempt++) {
        if (nrf.begin()) {
            gNrfHardwarePresent = true;
            gNrfBootPresent = true;
            break;
        }
        delay(50);
    }
    if (!gNrfHardwarePresent) {
        Serial.println(F("NRF24 hardware not found!"));
        if (DEBUG_MODE) {
            Serial.print(F("NRF pins CE="));
            Serial.print(PIN_CE);
            Serial.print(F(" CSN="));
            Serial.println(PIN_CSN);
            Serial.println(F("NRF: skipped — CU/tick-test without radio"));
        }
        return;
    }

    nrf.setDataRate(RF_SPEED);
    nrf.setPALevel(RF24_PA_MAX);
    nrf.setAutoAck(true);
    nrf.setRetries(4, 15);
    nrf.enableDynamicPayloads();
    randomSeed(analogRead(A7));

    for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
        nrf.openReadingPipe(i, nrfPipes[i]);
        controllerSlots[i].controllerId = 0;
        controllerSlots[i].connected = false;
        controllerSlots[i].lastSeenMs = 0;
        slotDroppedSinceMs[i] = 0;
    }
    nrf.openWritingPipe(nrfPipes[0]);

    raceChannel = nrfSelectRaceChannelAtBoot();
    switchToChannel(raceChannel);
    nrf.startListening();

    Serial.print(F("NRF Setup complete, raceCh="));
    Serial.println(raceChannel);
}

static void nrfHandleConnectReq(const uint8_t* packet) {
    uint8_t crc = crc8Simple(packet, 2);
    if (packet[2] != crc) {
        return;
    }

    uint8_t controllerId = packet[1];
    int8_t slot = findSlotByControllerId(controllerId);
    bool sessionReconnect = (slot >= 0 && controllerSlots[slot].controllerId == controllerId);

    if (sessionReconnect && !connectWindowActive()) {
        static uint32_t lastFastRelinkMs = 0;
        static uint8_t lastFastRelinkId = 0;
        uint32_t nowRelink = millis();
        if (controllerId == lastFastRelinkId && (nowRelink - lastFastRelinkMs) < 400) {
            return;
        }
        bool addOnActive = false;
        for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
            if (i != (uint8_t)slot && controllerSlots[i].connected) {
                addOnActive = true;
                break;
            }
        }
        nrfSendConnectAck(controllerId, (uint8_t)slot, true, addOnActive);
        lastFastRelinkMs = nowRelink;
        lastFastRelinkId = controllerId;
        return;
    }

    if (!connectWindowActive()) {
        return;
    }

    if (!connectWindowSeenReq) {
        connectWindowSeenReq = true;
        connectWindowStartMs = millis();
        if (DEBUG_NRF) {
            Serial.println(F("NRF connect: REQ received, timer reset"));
        }
    }

    static uint32_t lastOfferMs = 0;
    static uint8_t lastOfferId = 0;
    uint32_t now = millis();
    if (controllerId == lastOfferId && (now - lastOfferMs) < 400) {
        return;
    }

    if (!nrfReserveSlotForId(controllerId, &slot)) {
        nrfSendConnectReject(controllerId);
        return;
    }

    uint8_t suggestedSlot = (uint8_t)slot;
    uint8_t response[5] = { PKT_CONNECT_OFFER, sessionNonce, raceChannel, suggestedSlot, 0 };
    response[4] = crc8Simple(response, 4);
    if (DEBUG_NRF) {
        Serial.print(F("NRF CONNECT_OFFER id="));
        Serial.print(controllerId);
        Serial.print(F(" slot="));
        Serial.print(suggestedSlot);
        Serial.print(F(" raceCh="));
        Serial.println(raceChannel);
    }
    nrfWriteToHandheld(0, response, 5);
    lastOfferMs = now;
    lastOfferId = controllerId;
}

void handleNrfTraffic() {
    ensureConnectWindow();

    if (gNrfBootPresent && gNrfHardwarePresent && !nrf.isChipConnected()) {
        gNrfHardwarePresent = false;
        gNrfCommsError = true;
        if (DEBUG_NRF) {
            Serial.println(F("NRF ERROR: chip not responding"));
        }
    }

    if (!gNrfHardwarePresent) {
        (void)connectWindowActive();
        return;
    }

    if (connectWindowActive()) {
        nrfEnsurePairChannel();
    } else if (!carreraBusIsNrfPollSafe()) {
        nrfEnsureRaceChannelWhenIdle();
        expireNrfSlotTimeouts();
        return;
    }

    uint8_t pipeNum;
    const bool connectActive = connectWindowActive();
    uint8_t pktBudget = connectActive ? 24 : 8;

    while (pktBudget > 0) {
        if (!connectActive && !carreraBusIsNrfPollSafe()) {
            break;
        }

        if (!nrf.available(&pipeNum)) {
            break;
        }
        pktBudget--;

        uint8_t len = nrf.getDynamicPayloadSize();
        uint8_t packet[8];
        if (len == 0 || len > sizeof(packet)) {
            if (len == 0) {
                uint8_t junk;
                nrf.read(&junk, 1);
            } else {
                uint8_t junk[8];
                nrf.read(&junk, sizeof(junk));
            }
            continue;
        }
        nrf.read(packet, len);

        if (len == 4 && packet[0] == PKT_CONNECT_CONFIRM) {
            uint8_t crc = crc8Simple(packet, 3);
            if (packet[3] != crc) continue;
            uint8_t controllerId = packet[1];
            uint8_t nonce = packet[2];
            if (nonce != sessionNonce) continue;

            if (!connectWindowActive()) continue;

            int8_t slot = -1;
            bool addOnLink = false;
            for (uint8_t i = 0; i < MAX_NRF_SLOTS; i++) {
                if (controllerSlots[i].connected && controllerSlots[i].controllerId != controllerId) {
                    addOnLink = true;
                    break;
                }
            }

            slot = findSlotByControllerId(controllerId);
            if (slot < 0) {
                if (DEBUG_NRF) Serial.println(F("NRF CONNECT_ACK rejected: unknown id"));
                continue;
            }

            nrfSendConnectAck(controllerId, (uint8_t)slot, false, addOnLink);
            continue;
        }

        if (len == 3 && packet[0] == PKT_CONNECT_REJECT) {
            continue;
        }

        // 1-byte runtime speed+button (not during connect window: base on pair channel)
        if (len == 1) {
            if (connectWindowActive()) continue;
            if (pipeNum >= MAX_NRF_SLOTS || controllerSlots[pipeNum].controllerId == 0) {
                if (DEBUG_NRF && pipeNum < MAX_NRF_SLOTS && !runtimeIgnoredLogged[pipeNum]) {
                    Serial.print(F("NRF runtime ignored on pipe "));
                    Serial.println(pipeNum);
                    runtimeIgnoredLogged[pipeNum] = true;
                }
                continue;
            }
            if (!controllerSlots[pipeNum].connected) {
                nrfRestoreSlotFromPipe(pipeNum, "runtime");
            }
            runtimeIgnoredLogged[pipeNum] = false;

            bool currentBtn = (packet[0] & 0x80) ? true : false;
            int handheldSpeed = packet[0] & 0x7F;
            int mappedSpeed = map(handheldSpeed, 0, 127, 0, 255);

            nrfSpeed[pipeNum] = mappedSpeed;
            nrfButton[pipeNum] = currentBtn;
            controllerSlots[pipeNum].lastSeenMs = millis();
            hasActiveConnection = true;
            slotRelinkGraceUntilMs[pipeNum] = 0;
            addonStableSlots &= (uint8_t)~(1u << pipeNum);

            if (DEBUG_NRF && !HIDE_NRF_IN_DEBUG) {
                int rearVal = currentBtn ? 1 : 0;
                bool speedChangedEnough = (lastRxSpeed[pipeNum] < 0) ||
                    (abs(handheldSpeed - lastRxSpeed[pipeNum]) >= inputDeltaSteps);
                if (speedChangedEnough || rearVal != lastRxRear[pipeNum]) {
                    unsigned dutyPct = (unsigned)((mappedSpeed * 100UL) / 255UL);
                    Serial.print(F("RX Lane="));
                    Serial.print(pipeNum + 1);
                    Serial.print(F(" pwm0_255="));
                    Serial.print(mappedSpeed);
                    Serial.print(F(" duty%="));
                    Serial.print(dutyPct);
                    Serial.print(F(" Rear="));
                    Serial.print(rearVal);
                    Serial.print(F(" raw7="));
                    Serial.println(handheldSpeed);
                    lastRxSpeed[pipeNum] = handheldSpeed;
                    lastRxRear[pipeNum] = rearVal;
                }
            }
            continue;
        }

        if (len == 3 && packet[0] == PKT_HEARTBEAT) {
            if (connectWindowActive()) continue;
            uint8_t crc = crc8Simple(packet, 2);
            if (packet[2] == crc) {
                uint8_t cid = packet[1];
                int8_t slot = findSlotByControllerId(cid);
                if (slot >= 0) {
                    if (!controllerSlots[slot].connected) {
                        nrfRestoreSlotFromPipe((uint8_t)slot, "heartbeat");
                    } else {
                        controllerSlots[slot].lastSeenMs = millis();
                        hasActiveConnection = true;
                    }
                    slotRelinkGraceUntilMs[slot] = 0;
                    addonStableSlots &= (uint8_t)~(1u << slot);
                }
            }
            continue;
        }

        if (len == 3 && packet[0] == PKT_CONNECT_REQ) {
            nrfHandleConnectReq(packet);
            continue;
        }
    }

    nrfEnsureRaceChannelWhenIdle();
    expireNrfSlotTimeouts();
}

inline bool nrfRadioReady() {
    return gNrfHardwarePresent;
}

inline bool nrfRadioWasPresentAtBoot() {
    return gNrfBootPresent;
}

inline bool nrfRadioCommsError() {
    return gNrfCommsError;
}

inline bool nrfSlotHasConnectedController(uint8_t slot) {
    return slot < MAX_NRF_SLOTS && controllerSlots[slot].controllerId != 0 && controllerSlots[slot].connected;
}

#endif