# Carrera TX — developer guide (Digi Station / D4)

Short guide for the **Data Out** line (D4) to the Carrera CU on **JBS Digi Station** (Arduino Nano).  
Firmware: `jbs_carrera_bus.cpp` — **frame-bitmap** approach (no edge lookup in the ISR).

**Protocol reference:** Tower 2026 / Slotbaer D132 (6 controllers, Manchester IR).  
**Architecture:** `ARCHITECTURE.md`.

---

## 1. Overview

```text
CU sync (D2)                     Nano
     │                              │
     │  active-low ~75 ms           │  jbs_carrera_sync.cpp
     └──────────────────────────────►│  F1 (falling edge) = frame tick 0
                                     │
                                     │  jbs_carrera_bus.cpp
                                     │  F1: stop timer → bitmap build/patch in loop
                                     │  Timer1 @ 25 µs → TIMER1_COMPA_vect
                                     │  each tick: 1 bit from gFrameLineBits[]
                                     └──────────────────────────────► D4 → CU Data In
```

| Pin | Direction | Role |
|-----|-----------|------|
| D2 | IN | Sync from CU (INT0, active-low) |
| D4 | OUT | Manchester to CU Data In |

**Important:** the pin is set **only** in `ISR(TIMER1_COMPA_vect)` — no computation there, only bitmap lookup + `setLineFast`.  
Bitmap work runs in **`carreraBusService()`** in `loop()`: **at most 1 slot per call**. NRF SPI only in TX-idle gaps.

---

## 2. Frame-bitmap approach

### 2.1 Idea

The full **75 ms** frame (= **3000 ticks** @ 25 µs) is stored as **1 bit per tick**:

| Value | Line |
|-------|------|
| `1` | HIGH (idle) |
| `0` | LOW |

Storage: `gFrameLineBits[375]` bytes (3000 bits, LSB = first tick in that byte).

```text
┌─────────────────────────────────────────────────────────────┐
│ BUILD (loop — carreraBusService, NOT in ISR)                │
│  • First idle rebuild: sync-ack + idle HIGH (375 bytes)     │
│  • Then max 1 slot per service call (210-tick burst/clear)  │
│  • Per-slot dirty via commit; double-buffered snapshot      │
│  • NRF pairing: no slot build (sync-ack + idle HIGH)        │
└─────────────────────────────────────────────────────────────┘
                              ↓
┌─────────────────────────────────────────────────────────────┐
│ ISR (every 25 µs) — lookup + pin only                       │
│  level = gFrameLineBits[tick/8] bit (tick%8)                │
│  setLineFast(level); tick >= 3000 → force HIGH              │
└─────────────────────────────────────────────────────────────┘
```

### 2.2 Why bitmap?

The older approach (edge table + slot loop in the ISR) took too long per tick → missed Timer1 interrupts → pulses drifting (+25 µs per missed tick).  
Bitmap lookup is **O(1)** (~2–4 µs) and fits comfortably in the 25 µs/tick budget.

### 2.3 Sync-ack vs slot preamble

Two different “preambles” — do not confuse them:

| Part | Position | Duration | Where |
|------|----------|----------|-------|
| **Sync-ack** | Frame tick 0–7 | 8 × 25 µs = 200 µs LOW | Bitmap byte 0 = `0x00` |
| **Slot preamble** | Start of each burst | 20 LOW + 30 HIGH = 1.25 ms | Build: `frameBitmapWriteSlotBurst()` |

### 2.3b NRF pairing: CU output nulled

During `carreraBusSetNrfPairingActive(true)` (NRF connect window):

- **No** slot frames built
- F1 path: short sync-ack only via `carreraBusSyncAckOnly()`
- `carreraBusCommitSnapshot()` skipped while pairing active

After connect window closes: normal bitmap build resumes.

### 2.4 Slot starts (fixed, Tower 2026)

On-wire order: controllers **0 → 4 → 1 → 5 → 2 → 3**.

| Controller | Car | Start (ms) | Start (tick) | End (tick) |
|--------|-----|------------|--------------|------------|
| 0 | 1 | 15.0 | 600 | 809 |
| 4 | 5 | 23.0 | 920 | 1129 |
| 1 | 2 | 30.5 | 1220 | 1429 |
| 5 | 6 | 38.0 | 1520 | 1729 |
| 2 | 3 | 45.5 | 1820 | 2029 |
| 3 | 4 | 60.5 | 2420 | 2629 |

Firmware: `SLOT_START[]`, `BURST_TICKS = 210`, `FRAME_TICKS_NOMINAL = 3000`.

### 2.5 Build strategy

| Situation | Action |
|-----------|--------|
| First frame / pairing ended / full rebuild | Idle+sync-ack in early idle window; then 1 slot per service call |
| One controller gas/SW changed | Patch that slot when tick < slot start |
| Multiple controllers changed | 1 slot per `carreraBusService()` call, controller 0..5 (tick-test: physical order) |
| Transmit off | Clear slot region to idle HIGH |
| No dirty slots | No slot patch |

Source data: double **TxSnapshot** (`gSnapshot[2]`, read/write swap on commit).

---

## 3. Data bits and snapshot

### 3.1 Logical bits (per controller)

```text
bit:  0    1    2    3    4    5    6    7
      R1   R0   G3   G2   G1   G0   SW   R2
```

| Field | Meaning |
|-------|---------|
| R1 R0 + R2 | Controller address 0–5 (R2=1 → +4 on R0/R1) |
| G3..G0 | Speed 0–15 |
| SW | Lane-change button |

On the wire, data bits are **logically inverted** for Manchester (zero = HIGH→LOW, one = LOW→HIGH).

### 3.2 Example: all controllers gas=0, SW=0, transmit on

Scenario: 6 handhelds linked, each sends only its **controller address** (no gas, no SW), all `transmitMask` on.

**TxSnapshot** (as in firmware):

```cpp
static const struct {
    uint8_t throttle[6];
    uint8_t laneChange[6];
    uint8_t transmitMask[6];
} kSampleSnapshotAllControllersIdle = {
    { 0, 0, 0, 0, 0, 0 },   // gas 0 for R0..R5
    { 0, 0, 0, 0, 0, 0 },   // SW 0
    { 1, 1, 1, 1, 1, 1 },   // all controllers transmit
};
```

**Logical data bits** per controller (`fillControllerBits`, gas=0, SW=0) — bit7=R2 … bit0=R1:

```cpp
// Controller:  R0    R1    R2    R3    R4    R5
static const uint8_t kLogicalBitsByController[6] = {
    0x00, 0x02, 0x01, 0x03, 0x80, 0x82
};
```

| Controller | R2 | SW | G3..G0 | R1 | R0 | `kLogicalBits` (hex) |
|--------|----|----|--------|----|----|----------------------|
| R0 | 0 | 0 | 0000 | 0 | 0 | `0x00` |
| R1 | 0 | 0 | 0000 | 0 | 1 | `0x02` |
| R2 | 0 | 0 | 0000 | 1 | 0 | `0x01` |
| R3 | 0 | 0 | 0000 | 1 | 1 | `0x03` |
| R4 | 1 | 0 | 0000 | 0 | 0 | `0x80` |
| R5 | 1 | 0 | 0000 | 0 | 1 | `0x82` |

With gas=0 and SW=0, all **G** and **SW** bits are zero; only **controller address** (R1, R0, R2) differs per slot.

**Manchester on the line** (8 logical zeros): each bit = 500 µs HIGH→LOW (after preamble: 20× LOW + 30× HIGH).

---

## 4. Example `gFrameLineBits[]`

The full array is **375 bytes**. For the example above:

- Ticks **0–599**: idle HIGH → bytes **0–74** = `0xFF` except byte 0 sync-ack
- Ticks **600–809**: burst controller **R0**
- Ticks **810–919**: idle HIGH
- Ticks **920–1129**: burst **R4**, etc.

**Sync-ack (tick 0–7):** `gFrameLineBits[0] = 0x00` (LOW for first 8 ticks). From tick 8 the ISR reads the bitmap; tick 8+ is idle HIGH until slot 0.

### 4.1 Excerpt around slot 0 (controller R0, tick 600)

Bitmap index: `byteIdx = tick / 8`, bit = `tick % 8` (LSB first).

```cpp
// Fragment gFrameLineBits[] — R0, gas=0, SW=0
// byte[tick/8] @ 25 µs/tick; 1 = HIGH, 0 = LOW
//
// byte[  0]  tick 0-7      0x00   sync-ack LOW
// byte[ 74]  tick 592-599  0xFF   idle before slot 0
// byte[ 75]  tick 600-607  0x00   slot preamble: LOW start
// ... Manchester bytes through tick 809 ...
// byte[101]  tick 808-815  0xFF   idle after slot 0
```

**Note:** Manchester aligns to **tick** boundaries (10 ticks per half-bit), not byte boundaries. Hex values vary per byte (no fixed `0x0F/0xF0` pattern per byte).

### 4.2 Compact sample array (documentation)

Illustration only — **not** the full 375 bytes; production uses `gFrameLineBits[375]` in SRAM.

---

## 5. ISR (lookup only)

```cpp
ISR(TIMER1_COMPA_vect) {
    if (!gEnabled || gPin == 0xFF || !gFrameSynced) return;
    if (gFrameTick >= FRAME_TICKS_NOMINAL) {
        setLineFast(true);
    } else {
        setLineFast(lineHighFromBitmap(gFrameTick));
    }
    gFrameTick++;
}
```

Sync-ack: `gFrameLineBits[0] == 0x00`. No Manchester math in the ISR.

---

## 6. Loop → bus API

```text
loop / jbs_digital_v1.0.h
  carreraBusSetController(controller, gas, sw)
  carreraBusSetControllerTransmit(controller, true/false)
  carreraBusCommitSnapshot()     → marks per-slot dirty, swaps read/write snapshot

carreraBusService()              → rebuild idle / patch one dirty slot when safe
```

Patch is allowed when `tick < SLOT_START[controller]` (slot not yet started this frame).

---

## 7. Constants (Digi Station)

| Constant | Value | Meaning |
|----------|-------|---------|
| Sync-ack ticks | 8 | ~200 µs LOW after F1 |
| `PREAMBLE_LOW_TICKS` | 20 | 500 µs LOW (slot) |
| `PREAMBLE_HIGH_TICKS` | 30 | 750 µs HIGH (slot) |
| `PREAMBLE_TICKS` | 50 | 1.25 ms slot preamble |
| `BURST_TICKS` | 210 | 5.25 ms per slot |
| `FRAME_BITMAP_BYTES` | 375 | 3000 ticks @ 1 bit/tick |
| `FRAME_TICKS_NOMINAL` | 3000 | 75 ms; then HIGH until F1 |
| `SLOT_START[]` | 600,1220,1820,2420,920,1520 | See §2.4 |

---

## 8. SRAM (Nano)

| Item | Size |
|------|------|
| `gFrameLineBits[375]` | 375 B |
| `gSnapshot[2]` | ~36 B |
| `gLastBuiltSnap` | ~18 B |

Edge tables and double burst banks from older builds are removed.

---

## 9. Debug / tick-test

With `JBS_CFG_CARRERA_TICK_TEST true` (DEBUG only): all 6 slots use `CARRERA_TICK_PATTERN` as data bits; dirty all slots each F1.  
Production: `JBS_CFG_DEBUG_MODE false`, `CARRERA_TICK_TEST false`.

---

## 10. Files

| File | Role |
|------|------|
| `jbs_carrera_bus.cpp` | Bitmap build/patch, Timer1 ISR |
| `jbs_carrera_bus.h` | Public bus API |
| `jbs_carrera_sync.cpp` | D2 sync → F1 → `carreraBusOnSyncFrameIsr` |
| `jbs_digital_v1.0.h` | NRF → snapshot → commit |
| `jbs_config.h` | `PIN_CARRERA_DATA_IN` (2), `PIN_CARRERA_DATA_OUT` (4) |

---

*Firmware stamp: `jbs_version.h` (`JBS_FIRMWARE_STAMP`).*
