# JBS Digi Station

DIY wireless bridge for **Carrera Digital** slot car racing.

The Digi Station links **JBS “Luger” handheld controllers** (NRF24, 2.4 GHz) to a Carrera **Control Unit (CU)** using the **Tower / Wireless+ IR** protocol (Manchester, up to six controllers). It is **digital-only** — no analogue lane PWM.

This project is a focused sibling of the fuller **JBS Base Station** (analogue + digital). Both work with the same Luger handhelds.

**License:** [GNU GPL v3.0 or later](LICENSE)

---

## Features

- Up to **6** NRF24 handhelds → Carrera controllers (assignment order: first link → controller 6 / R5, then 5…1)
- **CU sync**-locked Manchester TX (Tower 2026 timing)
- Galvanic isolation path for CU sync/data (ISO154x + isolated supply)
- Safe **NRF pairing** window (CU slot bursts suppressed; sync-ack only)
- Per-controller **idle TX stop** (dongle-style) after prolonged zero throttle
- Optional **0.91″ 128×32 I2C OLED** status display (boot / NRF fault / pairing slots / dimmed race view)
- Optional **Carrera ID select** while pairing (`SELECT_SLOT_ID`): extra CONNECT presses cycle free IDs **6→1** on the OLED
- USB Serial debug at **38400** baud

---

## Hardware (typical)

| Part | Role |
|------|------|
| Arduino **Nano** (ATmega328P) | MCU |
| **NRF24L01+** (+ 3.3 V adapter) | Wireless to handhelds |
| **ISO154x** (e.g. ISO1540/1541) | Isolated CU sync + data |
| Isolated DC-DC (e.g. **B0505S**) + boost from CU | Nano supply when not on USB |
| CONNECT button, mode LED, NRF LED | Operator UI |
| Optional SSD1306 OLED | Status (I2C) |

### Main pins (Nano)

| Function | Pin |
|----------|-----|
| CU sync IN | **D2** (INT0) |
| CU data TX | **D4** |
| NRF CONNECT | **D6** |
| Mode LED | **D8** |
| NRF LED | **D9** |
| NRF CE / CSN | **A2** / **A3** |
| NRF SPI | **D11–D13** |
| OLED SDA / SCL | **A4** / **A5** |

Full wiring: **[PINOUT.md](PINOUT.md)**

---

## Firmware

| Item | Detail |
|------|--------|
| Sketch | `jbs_digi_station_v2.0.ino` |
| Board | Arduino Nano (ATmega328P) |
| Library | [RF24](https://github.com/nRF24/RF24) (NRF24) |
| Config | `jbs_config.h`, `jbs_debug_config.h` |
| Version stamp | `jbs_version.h` |

### Build / flash

1. Open the folder in Arduino IDE or CLI.
2. Install **RF24**.
3. Select **Arduino Nano**, matching processor (ATmega328P).
4. Upload `jbs_digi_station_v2.0.ino`.

Serial monitor: **38400** baud.

### Useful config flags

In `jbs_config.h`:

| Flag | Values | Effect |
|------|--------|--------|
| `DISPLAY_PRESENT` | `1` / `0` | `1` = compile OLED UI and probe I2C `0x3C`; `0` = display calls are no-ops |
| `SELECT_SLOT_ID` | `true` / `false` | `true` = optional Carrera ID pick during pair (needs display connected); `false` = auto assign only |

OLED UI and slot-select both require **`DISPLAY_PRESENT 1`** and a display that answers on I2C. Without hardware, the station keeps auto-assign behaviour.

Also in `jbs_debug_config.h`: `JBS_CFG_DEBUG_MODE` / `JBS_CFG_DEBUG_NRF` / `JBS_CFG_DEBUG_DIGITAL` — serial diagnostics.

---

## Quick start (track)

1. Power the station (USB for bench, or CU-isolated supply for track use).
2. Connect the isolated RJ12/MMJ link to the CU (sync + data + supply as per your PCB).
3. Short-press **CONNECT** on the station (opens pair window; default first free Carrera ID, usually **6**).
4. Optionally press **CONNECT** again while the window is open to **blink** and cycle free IDs **6→5→…→1** (OLED + `SELECT_SLOT_ID` only).
5. Put a Luger handheld into NRF connect mode (pair channel **100**) — may pair immediately after step 3 without selecting.
6. After ACK, race on the selected race channel (default preference **116**).
7. Mode LED: solid = CU sync OK; blink = sync lost. NRF LED: solid = session; patterns for pairing / fault.

Protocol details: **[NRF_PROTOCOL.md](NRF_PROTOCOL.md)**  
Design overview: **[ARCHITECTURE.md](ARCHITECTURE.md)**  
CU TX timing: **[CARRERA_TX_DEVELOPER.md](CARRERA_TX_DEVELOPER.md)**

---

## OLED status (optional)

When `DISPLAY_PRESENT` is `1` **and** a display answers on I2C:

| Phase | Content |
|-------|---------|
| Boot | Firmware stamp; `NRF ABSENT` / `NRF ERROR` or `CH nnn` + `CU` / `NO CU` |
| Pairing | Slot line Carrera IDs 1–6 left to right: `*` = free, digit = occupied, **blinking digit** = selected free (after extra CONNECT) |
| Race | Dimmed slot line, updated sparingly (no continuous I2C) |

### Carrera ID select (`SELECT_SLOT_ID`)

| Step | Station | Handheld |
|------|---------|----------|
| 1 | Short CONNECT → pair window; first free ID reserved (same as auto order) | Wait (or pair now for default) |
| 2 | Further CONNECT → selected ID blinks; cycle free slots **6→1→6** | Wait |
| 3 | — | CONNECT → assigned the currently selected Carrera ID |

Requires OLED connected. Relink of an existing handheld does not enter slot select.

---

## Repository layout

| Path | Purpose |
|------|---------|
| `jbs_digi_station_v2.0.ino` | Setup / loop |
| `jbs_nrf24_v1.0.h` | Radio, pairing, runtime |
| `jbs_digital_v1.0.h` | NRF → Carrera mapping, CU drive |
| `jbs_carrera_bus.*` / `jbs_carrera_sync.*` | Manchester TX + sync |
| `jbs_display.*` | Optional OLED UI |
| `jbs_config.h` | Pins and display constants |

---

## Related JBS projects

- **JBS Base Station** — analogue + digital base (Mega-class builds)
- **JBS Luger Controller** — NRF24 handheld throttle

All are hobby / DIY projects for personal Carrera Digital use.

---

## Disclaimer

Not affiliated with Carrera Toys GmbH. Use at your own risk. Isolate the CU interface properly; never feed track/CU voltages into the Nano without regulation and isolation as designed.
