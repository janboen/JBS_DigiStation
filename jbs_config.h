#ifndef JBS_CONFIG_H
#define JBS_CONFIG_H

/*
 * JBS Digi Station — hardware pin and timing constants (Arduino Nano ATmega328P).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version. See <https://www.gnu.org/licenses/>.
 */

#include <Arduino.h>

// --- UI ---
const uint8_t PIN_MODE_LED = 8;
const uint8_t PIN_NRF_LED = 9;
const uint8_t PIN_NRF_CONNECT = 6;

// --- NRF24L01+ (CE/CSN; MOSI/MISO/SCK = D11–D13) ---
const uint8_t PIN_CE = A2;
const uint8_t PIN_CSN = A3;

/** Tower sync IN: D2 (INT0) <- ISO1541 <- CU sync (~75 ms, active-low). */
const uint8_t PIN_CARRERA_DATA_IN = 2;
/** Tower data TX: D4 -> ISO1541 -> CU Data In (Manchester). */
const uint8_t PIN_CARRERA_DATA_OUT = 4;

const uint8_t MAX_NRF_SLOTS = 6;

/** No RX on a paired pipe for this long → slot stale, speed zeroed. */
constexpr uint16_t NRF_TIMEOUT_MS = 900;
/** CONNECT button: presses longer than this are not treated as short press. */
constexpr uint16_t LONG_PRESS_MS = 2000;
/** Dropped controller: NRF LED relink blink stops after this (session slot kept). */
constexpr uint16_t IGNORE_DROPPED_NRF_CONNECTION_SEC = 60;

// --- Optional I2C status display (SSD1306 0.91" 128x32 typical) ---
/** 1: probe I2C and drive UI when present. 0: display code is no-ops (must be #define for #if). */
#define DISPLAY_PRESENT 1
/** Hardware I2C on ATmega328P Nano (Wire). */
const uint8_t PIN_DISPLAY_SDA = A4;
const uint8_t PIN_DISPLAY_SCL = A5;
constexpr uint16_t H_RESOLUTION = 128;
constexpr uint16_t V_RESOLUTION = 32;
/** Contrast as % of max (SSD1306 has no backlight; mapped to contrast register). */
constexpr uint8_t ACTIVE_BACKGROUND = 100;
constexpr uint8_t DIMMED_BACKGROUND = 25;
/** Boot splash duration (ms) before pair/race UI. */
constexpr uint16_t DISPLAY_BOOT_MS = 4000;
constexpr uint8_t DISPLAY_I2C_ADDR = 0x3C;

/**
 * true: while pair window open, extra CONNECT presses cycle free Carrera IDs (blink on OLED).
 * First free is still the default; handheld may REQ immediately. Requires a connected display.
 * false: auto assign only (DIGITAL_CONTROLLER_ASSIGN_ORDER).
 */
#define SELECT_SLOT_ID true

#endif
