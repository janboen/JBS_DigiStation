/*
 * I2C OLED status UI for JBS Digi Station (SSD1306-compatible).
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "jbs_display.h"
#include "jbs_debug_config.h"
#include "jbs_version.h"

#if DISPLAY_PRESENT

#include <Wire.h>
#include <string.h>

extern uint8_t raceChannel;
extern bool hasActiveConnection;
extern bool gNrfHardwarePresent;
extern bool gNrfBootPresent;
extern bool gNrfCommsError;
bool connectWindowActive();
bool carreraBusIsNrfPairingActive();
bool carreraTowerSyncOk();
void digitalFillCarreraOccupied(bool occupiedCarrera1to6[6]);
bool slotSelectBlinkActive();
int8_t slotSelectPendingCarreraId();

// Match jbs_nrf24_v1.0.h (display.cpp is a separate TU).
#ifndef NRF_PAIR_CHANNEL
#define NRF_PAIR_CHANNEL 100
#endif

// --- SSD1306 low-level -------------------------------------------------------

static bool gConnected = false;
static uint8_t gContrast = 0;

static const uint8_t FONT5X7[] PROGMEM = {
    0x00, 0x00, 0x00, 0x00, 0x00, // space
    0x00, 0x00, 0x5F, 0x00, 0x00, // !
    0x00, 0x07, 0x00, 0x07, 0x00, // "
    0x14, 0x7F, 0x14, 0x7F, 0x14, // #
    0x24, 0x2A, 0x7F, 0x2A, 0x12, // $
    0x23, 0x13, 0x08, 0x64, 0x62, // %
    0x36, 0x49, 0x55, 0x22, 0x50, // &
    0x00, 0x05, 0x03, 0x00, 0x00, // '
    0x00, 0x1C, 0x22, 0x41, 0x00, // (
    0x00, 0x41, 0x22, 0x1C, 0x00, // )
    0x08, 0x2A, 0x1C, 0x2A, 0x08, // *
    0x08, 0x08, 0x3E, 0x08, 0x08, // +
    0x00, 0x50, 0x30, 0x00, 0x00, // ,
    0x08, 0x08, 0x08, 0x08, 0x08, // -
    0x00, 0x60, 0x60, 0x00, 0x00, // .
    0x20, 0x10, 0x08, 0x04, 0x02, // /
    0x3E, 0x51, 0x49, 0x45, 0x3E, // 0
    0x00, 0x42, 0x7F, 0x40, 0x00, // 1
    0x42, 0x61, 0x51, 0x49, 0x46, // 2
    0x21, 0x41, 0x45, 0x4B, 0x31, // 3
    0x18, 0x14, 0x12, 0x7F, 0x10, // 4
    0x27, 0x45, 0x45, 0x45, 0x39, // 5
    0x3C, 0x4A, 0x49, 0x49, 0x30, // 6
    0x01, 0x71, 0x09, 0x05, 0x03, // 7
    0x36, 0x49, 0x49, 0x49, 0x36, // 8
    0x06, 0x49, 0x49, 0x29, 0x1E, // 9
    0x00, 0x36, 0x36, 0x00, 0x00, // :
    0x00, 0x56, 0x36, 0x00, 0x00, // ;
    0x00, 0x08, 0x14, 0x22, 0x41, // <
    0x14, 0x14, 0x14, 0x14, 0x14, // =
    0x41, 0x22, 0x14, 0x08, 0x00, // >
    0x02, 0x01, 0x51, 0x09, 0x06, // ?
    0x32, 0x49, 0x79, 0x41, 0x3E, // @
    0x7E, 0x11, 0x11, 0x11, 0x7E, // A
    0x7F, 0x49, 0x49, 0x49, 0x36, // B
    0x3E, 0x41, 0x41, 0x41, 0x22, // C
    0x7F, 0x41, 0x41, 0x22, 0x1C, // D
    0x7F, 0x49, 0x49, 0x49, 0x41, // E
    0x7F, 0x09, 0x09, 0x01, 0x01, // F
    0x3E, 0x41, 0x41, 0x51, 0x32, // G
    0x7F, 0x08, 0x08, 0x08, 0x7F, // H
    0x00, 0x41, 0x7F, 0x41, 0x00, // I
    0x20, 0x40, 0x41, 0x3F, 0x01, // J
    0x7F, 0x08, 0x14, 0x22, 0x41, // K
    0x7F, 0x40, 0x40, 0x40, 0x40, // L
    0x7F, 0x02, 0x04, 0x02, 0x7F, // M
    0x7F, 0x04, 0x08, 0x10, 0x7F, // N
    0x3E, 0x41, 0x41, 0x41, 0x3E, // O
    0x7F, 0x09, 0x09, 0x09, 0x06, // P
    0x3E, 0x41, 0x51, 0x21, 0x5E, // Q
    0x7F, 0x09, 0x19, 0x29, 0x46, // R
    0x46, 0x49, 0x49, 0x49, 0x31, // S
    0x01, 0x01, 0x7F, 0x01, 0x01, // T
    0x3F, 0x40, 0x40, 0x40, 0x3F, // U
    0x1F, 0x20, 0x40, 0x20, 0x1F, // V
    0x7F, 0x20, 0x18, 0x20, 0x7F, // W
    0x63, 0x14, 0x08, 0x14, 0x63, // X
    0x03, 0x04, 0x78, 0x04, 0x03, // Y
    0x61, 0x51, 0x49, 0x45, 0x43, // Z
};

static uint8_t fontIndex(char c) {
    if (c < 32 || c > 90) {
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 32);
        } else {
            return 0;
        }
    }
    return (uint8_t)(c - 32);
}

static void ssdCmd(uint8_t cmd) {
    Wire.beginTransmission(DISPLAY_I2C_ADDR);
    Wire.write((uint8_t)0x00);
    Wire.write(cmd);
    Wire.endTransmission();
}

static void ssdCmd2(uint8_t a, uint8_t b) {
    Wire.beginTransmission(DISPLAY_I2C_ADDR);
    Wire.write((uint8_t)0x00);
    Wire.write(a);
    Wire.write(b);
    Wire.endTransmission();
}

static bool i2cProbe(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

static void ssdSetContrast(uint8_t pct) {
    if (pct > 100) {
        pct = 100;
    }
    gContrast = (uint8_t)((uint16_t)pct * 255u / 100u);
    ssdCmd2(0x81, gContrast);
}

static void ssdClear() {
    for (uint8_t page = 0; page < 4; page++) {
        ssdCmd(0xB0 | page);
        ssdCmd(0x00);
        ssdCmd(0x10);
        for (uint8_t col = 0; col < H_RESOLUTION; ) {
            Wire.beginTransmission(DISPLAY_I2C_ADDR);
            Wire.write((uint8_t)0x40);
            uint8_t n = 16;
            if ((uint16_t)col + n > H_RESOLUTION) {
                n = (uint8_t)(H_RESOLUTION - col);
            }
            for (uint8_t i = 0; i < n; i++) {
                Wire.write((uint8_t)0x00);
            }
            Wire.endTransmission();
            col = (uint8_t)(col + n);
        }
    }
}

static void ssdDrawChar(uint8_t x, uint8_t page, char c, bool large) {
    uint8_t idx = fontIndex(c);
    uint8_t cols[5];
    for (uint8_t i = 0; i < 5; i++) {
        cols[i] = pgm_read_byte(&FONT5X7[idx * 5 + i]);
    }

    if (!large) {
        if (page > 3 || x >= H_RESOLUTION) {
            return;
        }
        ssdCmd(0xB0 | page);
        ssdCmd(0x00 | (x & 0x0F));
        ssdCmd(0x10 | (x >> 4));
        Wire.beginTransmission(DISPLAY_I2C_ADDR);
        Wire.write((uint8_t)0x40);
        for (uint8_t i = 0; i < 5; i++) {
            Wire.write(cols[i]);
        }
        Wire.write((uint8_t)0x00);
        Wire.endTransmission();
        return;
    }

    // 2x scale: two pages, 10 px wide (5 font cols x2) — fits "* * * * * *" on 128 px
    if (page > 2 || (uint16_t)x + 10 > H_RESOLUTION) {
        return;
    }
    for (uint8_t p = 0; p < 2; p++) {
        ssdCmd(0xB0 | (page + p));
        ssdCmd(0x00 | (x & 0x0F));
        ssdCmd(0x10 | (x >> 4));
        Wire.beginTransmission(DISPLAY_I2C_ADDR);
        Wire.write((uint8_t)0x40);
        for (uint8_t i = 0; i < 5; i++) {
            uint8_t src = cols[i];
            uint8_t out = 0;
            for (uint8_t b = 0; b < 4; b++) {
                if (src & (1u << (b + p * 4))) {
                    out |= (uint8_t)(0x03u << (b * 2));
                }
            }
            Wire.write(out);
            Wire.write(out);
        }
        Wire.endTransmission();
    }
}

static void ssdDrawText(uint8_t x, uint8_t page, const char* s, bool large) {
    uint8_t cx = x;
    // Large glyphs are 10 px (5 cols x2); keep step 10 so six slots + spaces fit on 128 px.
    const uint8_t step = large ? 10 : 6;
    while (*s) {
        if ((uint16_t)cx + step > H_RESOLUTION) {
            break;
        }
        ssdDrawChar(cx, page, *s++, large);
        cx = (uint8_t)(cx + step);
    }
}

static bool ssdBegin() {
    Wire.begin();
    delay(50);
    if (!i2cProbe(DISPLAY_I2C_ADDR)) {
        return false;
    }

    ssdCmd(0xAE);
    ssdCmd2(0xD5, 0x80);
    ssdCmd2(0xA8, (uint8_t)(V_RESOLUTION - 1));
    ssdCmd2(0xD3, 0x00);
    ssdCmd(0x40);
    ssdCmd2(0x8D, 0x14);
    ssdCmd2(0x20, 0x00);
    ssdCmd(0xA1);
    ssdCmd(0xC8);
    ssdCmd2(0xDA, V_RESOLUTION == 32 ? 0x02 : 0x12);
    ssdSetContrast(ACTIVE_BACKGROUND);
    ssdCmd2(0xD9, 0xF1);
    ssdCmd2(0xDB, 0x40);
    ssdCmd(0xA4);
    ssdCmd(0xA6);
    ssdCmd(0xAF);
    ssdClear();
    return true;
}

static void ssdSleep(bool on) {
    ssdCmd(on ? 0xAE : 0xAF);
}

// --- UI ----------------------------------------------------------------------

enum DisplayMode : uint8_t {
    DISP_BOOT = 0,
    DISP_FAULT,
    DISP_PAIR,
    DISP_RACE,
    DISP_OFF,
};

static DisplayMode gMode = DISP_BOOT;
static uint32_t gBootUntilMs = 0;
static bool gRacePainted = false;
static char gLastLine1[22];
static char gLastLine2[22];
static char gLastPair[20];
static char gLastChLine[12];

static void copyTrunc(char* dst, size_t dstSize, const char* src) {
    if (dstSize == 0) {
        return;
    }
    size_t n = 0;
    while (src[n] && n + 1 < dstSize) {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
}

static void paintTwoLines(const char* l1, const char* l2, uint8_t contrastPct) {
    if (!gConnected) {
        return;
    }
    if (strcmp(gLastLine1, l1) == 0 && strcmp(gLastLine2, l2) == 0 &&
        gContrast == (uint8_t)((uint16_t)contrastPct * 255u / 100u)) {
        return;
    }
    copyTrunc(gLastLine1, sizeof(gLastLine1), l1);
    copyTrunc(gLastLine2, sizeof(gLastLine2), l2);
    ssdSleep(false);
    ssdSetContrast(contrastPct);
    ssdClear();
    ssdDrawText(0, 0, l1, false);
    ssdDrawText(0, 2, l2, false);
}

static void paintSlotView(const char* line, uint8_t channel, uint8_t contrastPct) {
    if (!gConnected) {
        return;
    }
    char chLine[12];
    snprintf(chLine, sizeof(chLine), "CH %u", (unsigned)channel);
    const uint8_t wantContrast = (uint8_t)((uint16_t)contrastPct * 255u / 100u);
    if (strcmp(gLastPair, line) == 0 && strcmp(gLastChLine, chLine) == 0 && gContrast == wantContrast) {
        return;
    }
    copyTrunc(gLastPair, sizeof(gLastPair), line);
    copyTrunc(gLastChLine, sizeof(gLastChLine), chLine);
    gLastLine1[0] = '\0';
    gLastLine2[0] = '\0';
    ssdSleep(false);
    ssdSetContrast(contrastPct);
    ssdClear();
    // "* * * * * *" = 11 glyphs x 10 px = 110; center on 128
    ssdDrawText(9, 1, line, true);
    // Small "CH nnn" on bottom page (8 px under 2x slot glyphs)
    uint8_t chLen = 0;
    while (chLine[chLen]) {
        chLen++;
    }
    uint8_t chWidth = (uint8_t)(chLen * 6u);
    uint8_t chX = (H_RESOLUTION > chWidth) ? (uint8_t)((H_RESOLUTION - chWidth) / 2u) : 0;
    ssdDrawText(chX, 3, chLine, false);
}

static void buildBootLine2(char* out, size_t outSize) {
    if (!gNrfHardwarePresent && !gNrfBootPresent) {
        copyTrunc(out, outSize, "NRF ABSENT");
        return;
    }
    if (gNrfCommsError) {
        copyTrunc(out, outSize, "NRF ERROR");
        return;
    }
    char buf[22];
    snprintf(buf, sizeof(buf), "CH %u %s", (unsigned)raceChannel,
             carreraTowerSyncOk() ? "CU" : "NO CU");
    copyTrunc(out, outSize, buf);
}

static void buildPairLine(char* out, size_t outSize) {
    bool occ[6];
    digitalFillCarreraOccupied(occ);
    const bool blinkUi = slotSelectBlinkActive();
    const int8_t sel = blinkUi ? slotSelectPendingCarreraId() : (int8_t)-1;
    const bool blinkOn = blinkUi && (((millis() / 250UL) % 2UL) == 0UL);
    // Carrera IDs 1..6 left to right; * = free, digit = occupied, blink digit = selected free
    char tmp[20];
    uint8_t n = 0;
    for (uint8_t c = 0; c < 6 && n + 2 < sizeof(tmp); c++) {
        if (c) {
            tmp[n++] = ' ';
        }
        if (occ[c]) {
            tmp[n++] = (char)('1' + c);
        } else if (sel == (int8_t)c) {
            tmp[n++] = blinkOn ? (char)('1' + c) : ' ';
        } else {
            tmp[n++] = '*';
        }
    }
    tmp[n] = '\0';
    copyTrunc(out, outSize, tmp);
}

static bool nrfFaultActive() {
    return !gNrfHardwarePresent || gNrfCommsError;
}

void displayBegin() {
    gConnected = false;
    gMode = DISP_BOOT;
    gBootUntilMs = 0;
    gRacePainted = false;
    gLastLine1[0] = '\0';
    gLastLine2[0] = '\0';
    gLastPair[0] = '\0';
    gLastChLine[0] = '\0';

    if (!ssdBegin()) {
        gConnected = false;
        return;
    }
    gConnected = true;
    gBootUntilMs = millis() + (uint32_t)DISPLAY_BOOT_MS;

    char l2[22];
    buildBootLine2(l2, sizeof(l2));
    paintTwoLines(JBS_FIRMWARE_STAMP, l2, ACTIVE_BACKGROUND);
}

bool displayIsConnected() {
    return gConnected;
}

void displayService(uint32_t nowMs) {
    if (!gConnected) {
        return;
    }

    if (nrfFaultActive()) {
        if (gMode != DISP_FAULT) {
            gMode = DISP_FAULT;
            gRacePainted = false;
            gLastLine1[0] = '\0';
            gLastLine2[0] = '\0';
        }
        char l2[22];
        if (gNrfCommsError) {
            copyTrunc(l2, sizeof(l2), "NRF ERROR");
        } else {
            copyTrunc(l2, sizeof(l2), "NRF ABSENT");
        }
        paintTwoLines(JBS_FIRMWARE_STAMP, l2, ACTIVE_BACKGROUND);
        return;
    }

    if (gMode == DISP_BOOT) {
        if ((int32_t)(nowMs - gBootUntilMs) < 0) {
            char l2[22];
            buildBootLine2(l2, sizeof(l2));
            paintTwoLines(JBS_FIRMWARE_STAMP, l2, ACTIVE_BACKGROUND);
            return;
        }
        gMode = DISP_OFF;
        gLastLine1[0] = '\0';
        gLastLine2[0] = '\0';
        gLastPair[0] = '\0';
        gLastChLine[0] = '\0';
    }

    const bool pairing = connectWindowActive() || carreraBusIsNrfPairingActive();
    if (pairing) {
        if (gMode != DISP_PAIR) {
            gMode = DISP_PAIR;
            gRacePainted = false;
            gLastPair[0] = '\0';
            gLastChLine[0] = '\0';
        }
        char line[20];
        buildPairLine(line, sizeof(line));
        paintSlotView(line, NRF_PAIR_CHANNEL, ACTIVE_BACKGROUND);
        return;
    }

    // Race / idle with radio OK: paint once dimmed, then no I2C until mode change.
    if (gMode != DISP_RACE) {
        gMode = DISP_RACE;
        gRacePainted = false;
    }
    if (!gRacePainted) {
        char line[20];
        buildPairLine(line, sizeof(line));
        gLastPair[0] = '\0';
        gLastChLine[0] = '\0';
        paintSlotView(line, raceChannel, DIMMED_BACKGROUND);
        gRacePainted = true;
    }
}

void displayPrintBootDebug() {
    if (DEBUG_MODE) {
        Serial.print(F("DISPLAY_PRESENT     "));
        Serial.println(DISPLAY_PRESENT ? F("ON ") : F("OFF"));
        Serial.print(F("display connected   "));
        Serial.println(gConnected ? F("YES") : F("NO "));
        if (DEBUG_DIGITAL) {
            Serial.print(F("display I2C addr    0x"));
            Serial.println(DISPLAY_I2C_ADDR, HEX);
            Serial.print(F("display res         "));
            Serial.print(H_RESOLUTION);
            Serial.print('x');
            Serial.println(V_RESOLUTION);
        }
    }
}

#else // !DISPLAY_PRESENT

void displayBegin() {}
bool displayIsConnected() {
    return false;
}
void displayService(uint32_t) {}
void displayPrintBootDebug() {
    if (DEBUG_MODE) {
        Serial.println(F("DISPLAY_PRESENT     OFF"));
        Serial.println(F("display connected   NO "));
    }
}

#endif
