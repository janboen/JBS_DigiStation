# JBS Digi Station — pinout (Arduino Nano)

Carrera Digital only. Firmware: `jbs_digi_station_v2.0.ino` and modules in this folder.  
Source constants: `jbs_config.h`.  
System overview: `ARCHITECTURE.md`.  

Pin-compatible **LGT8F328P** boards are supported at **16 MHz** (Clock Divider = 2); 32 MHz is not usable with the NRF24 on this board.

---

## Nano pin summary

| Function | Nano pin | MCU | Direction | Notes |
|----------|----------|-----|-----------|-------|
| **CU Sync IN** | **D2** | PD2 / INT0 | Input | ← ISO1541 ← CU sync (~75 ms, active-low) |
| **CU Data TX** | **D4** | PD4 | Output | Manchester → ISO1541 → CU Data In |
| **NRF Connect** | **D6** | PD6 | Input | `INPUT_PULLUP`, short press = pairing window |
| **Mode LED** | **D8** | PB0 | Output | On = sync OK; blink = sync loss |
| **NRF status LED** | **D9** | PB1 | Output | Link / pairing indication |
| **NRF CE** | **A2** | PC2 | Output | Chip enable (same pins as handheld) |
| **NRF CSN** | **A3** | PC3 | Output | SPI chip select |
| **NRF MOSI** | **D11** | PB3 | SPI out | Hardware SPI |
| **NRF MISO** | **D12** | PB4 | SPI in | Hardware SPI |
| **NRF SCK** | **D13** | PB5 | SPI clk | Hardware SPI |
| **USB Serial TX** | **D1** | PD1 | — | Debug 38400 baud |
| **USB Serial RX** | **D0** | PD0 | — | Flash + monitor |
| **Reset** | **RST** | — | — | Button on underside of Nano |

---

## NRF24L01+ — full wiring

Firmware uses the **RF24** library with **hardware SPI**. Only the module pins below need to be connected.  
**IRQ** on the module is **not** used — leave unconnected.

### Module → Arduino Nano

| NRF24L01+ pin | To Nano | Type | Notes |
|---------------|---------|------|-------|
| **VCC** | **3.3 V** | Power | **Never 5 V** on the module |
| **GND** | **GND** | Power | Common with Nano GND |
| **CE** | **A2** | Digital | `PIN_CE` — chip enable |
| **CSN** (CS) | **A3** | Digital | `PIN_CSN` — SPI chip select |
| **SCK** | **D13** | SPI | Serial clock |
| **MOSI** | **D11** | SPI | Master out → module in |
| **MISO** | **D12** | SPI | Module out → master in |
| **IRQ** | — | — | **Do not connect** (not used in firmware) |

### Wiring (short)

```text
NRF module          Nano
──────────          ────
VCC        ───────  3V3   (adapter board or own 3.3 V reg)
GND        ───────  GND
CE         ───────  A2
CSN        ───────  A3
SCK        ───────  D13
MOSI       ───────  D11
MISO       ───────  D12
```

Same **CE/CSN** convention as the **handheld** (`handheld_config.h`: A2/A3).

### Recommended hardware

| Part | Reason |
|------|--------|
| **NRF24 module with 3.3 V reg + capacitors** | Stable SPI during TX bursts |
| **Short wires** (< 10 cm) for SPI | Less 2.4 GHz interference |
| **Optional 10–100 µF** across VCC/GND on module | PA_MAX current peaks |

### NRF power

| Source | Use |
|--------|-----|
| **3.3 V** from NRF adapter board | Normal (recommended) |
| Nano **3V3** pin | Only if module draws little current; measure under load |
| Nano **5 V** | **Forbidden** on NRF module VCC |

---

## NRF UI (separate from the module)

| Part | Pin | Wiring |
|------|-----|--------|
| **Connect button** | **D6** | One side to D6, other side to **GND** (internal pull-up) |
| **Status LED** | **D9** | Anode via resistor (330 Ω) to D9, cathode to GND |

### NRF status LED (D9)

| State | LED |
|-------|-----|
| No session | Off |
| Connect window / discovery | Blink ~250 ms |
| Unstable link | Blink ~120 ms |
| Active NRF session | On |

### NRF Connect (D6)

- Short press to GND: open pairing window (channel **100**).
- While the window is open and `SELECT_SLOT_ID` + OLED are active: further short presses cycle free Carrera IDs **6→1** (blinking digit on display).
- No long-press actions on Digi Station v2.

### Radio behaviour (production)

- Up to **6** handhelds: default 1st link → controller 5 (Carrera **6**), 2nd → 4, … 6th → 0.
- Optional ID select: see `SELECT_SLOT_ID` in `jbs_config.h` (requires display).
- **30 s idle TX stop** per controller on CU (gas 0 + unchanged SW).
- Without NRF module: firmware continues (CU / tick-test); Serial reports *NRF24 hardware not found!*

---

## Carrera CU (via ISO1541)

```text
Nano D2 (Sync IN)  ◄── ISO1541 ◄── CU RJ12 sync
Nano D4 (Data TX)  ──► ISO1541 ──► CU RJ12 Data In
```

| ISO1541 | Connection |
|---------|------------|
| VCC1, GND | Nano 5 V rail + GND |
| VCC2, GND2 | CU side (isolated; no common GND with Nano) |
| Channel 1 | Sync line (D2) |
| Channel 2 | Data line (D4) |

| RJ12 pin (CU) | Function |
|---------------|----------|
| 2 | Dongle supply (LDO → Nano 5 V) |
| 4 | Data In (to CU) |
| 6 | Sync (from CU) |

---

## Mode LED (D8)

| State | LED |
|-------|-----|
| Good CU sync | Steady on |
| Sync loss | Blink ~300 ms |

---

## Optional I2C OLED (0.91" 128×32 SSD1306)

Always included in firmware. Boot probes `DISPLAY_I2C_ADDR` (0x3C); UI and `SELECT_SLOT_ID` activate only if a display answers. Serial: `Display: present` / `Display: absent`.

| OLED | Nano |
|------|------|
| VCC | 5V or 3V3 (per module) |
| GND | GND |
| SDA | **A4** |
| SCL | **A5** |

Info-only UI: boot splash, NRF ABSENT/ERROR, pairing slots (`*` free, digit occupied, blinking digit = selected free), race once dimmed, channel line under slots.

---

## Firmware behaviour

- Serial: **38400 baud**.
- TX: frame bitmap; ISR = lookup only (`jbs_carrera_bus.cpp`).
- Shared helpers / globals / debug: **`jbs_helpers.cpp`**.
- TX details: **`CARRERA_TX_DEVELOPER.md`**.

## SRAM (Nano)

| Item | SRAM |
|------|------|
| `gFrameLineBits[375]` | 375 B |
| `gSnapshot[2]` | ~36 B |
| `gLastBuiltSnap` | ~18 B |

## Libraries

- **RF24** (same version as handheld project)
