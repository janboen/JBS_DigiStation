# JBS Digi Station — Architecture

**Firmware reference:** `jbs_digi_station - v2.0`  
**License:** GNU General Public License v3.0 or later

---

## Executive summary

The **JBS Digi Station** is a DIY wireless controller bridge for **Carrera Digital slot car racing** (Control Unit families compatible with the **132/124 Digital** ecosystem, e.g. CU “Tower” layouts using the **Tower 2026 Manchester** infrared protocol on six controllers).

It complements the standard Carrera wired or handheld controllers with the **JBS "Luger" Controllers** (custom 2.4 GHz NRF24 handhelds) while presenting **standard Tower IR controller data** to the Carrera Control Unit (CU). This Digi Station does **not** drive analog lane PWM; it is **digital-only**: receive throttle and lane-change from up to six handhelds, map them to Carrera controller IDs R0–R5, and transmit Manchester bursts on the CU data line in lockstep with CU sync.

**Hardware target:** Arduino Nano (ATmega328P) or pin-compatible LGT8F328P at 16 MHz (Clock Divider 2), one NRF24L01+ radio, galvanic isolation (ISO1541) between MCU and CU sync/data lines. 32 MHz is not usable with the NRF24 on this board.

The **JBS Digi Station** is a downscaled version of the **JBS Base Station** which supports analogue (wired and wireless) and digital mode (wireless only).
Both **JBS Base Station** and **JBS Digi Station** work in conjunction with the **JBS "Luger" Controller**
The "Luger" is a wireless controller that provides trigger action, speed curve, brake/coasting and various calibration controls.
All systems are developed for DIY/hobby purposes. 

---

## 1. Problem space and design intent

| Stakeholder need | How the station addresses it |
|------------------|------------------------------|
| DIY builders want wireless throttles on a real Carrera Digital track | NRF handhelds + open pairing protocol; CU sees normal controller traffic |
| CU timing is authoritative | Station **listens** to CU sync (F1); it does not generate the frame clock |
| Six racers on one CU | Up to six NRF pipes; controller assignment order R5 → R0 on first connect |
| Safe pairing without ghost driving | Pairing window zeros CU output and stops slot bursts; only sync-ack to CU |
| Predictable real-time on a small MCU | Thin Timer1 ISR (bitmap lookup only); all protocol work in `loop()` |

The architecture deliberately **separates** three concerns:

1. **Wireless ingress** — NRF24 pairing and runtime packets.  
2. **Digital domain model** — controller state, idle-stop policy, snapshot to TX buffer.  
3. **CU egress** — sync-locked Manchester bitmap on the Tower data pin.

---

## 2. System context

```text
  ┌─────────────┐     2.4 GHz NRF      ┌──────────────────┐    ISO1541    ┌─────────────┐
  │ Handheld 1  │◄────────────────────►│                  │◄── sync IN ──│             │
  │ Handheld 2  │◄────────────────────►│  JBS Digi        │── data OUT ─►│ Carrera CU  │
  │   … (≤6)    │   throttle + SW      │  Station (Nano)  │              │  (Digital)  │
  └─────────────┘                      └──────────────────┘              └──────┬──────┘
                                                                                 │
                                                                                 ▼
                                                                          Slot cars on track
```

**External actors**

| Actor | Interface | Role |
|-------|-----------|------|
| Handheld controller | NRF24 (pair ch 100, race ch 108–124) | Sends CONNECT handshake and 1-byte runtime frames |
| Carrera CU | Sync IN (active-low ~75 ms frame), Data IN (Manchester) | Master frame clock; decodes controller bursts |
| Operator | CONNECT button on station | Opens pairing window; with OLED + `SELECT_SLOT_ID`, further presses cycle free Carrera IDs |
| USB serial | 38400 baud | Optional monitoring (production: typically unused) |

---

## 3. Logical architecture (production)

```mermaid
flowchart TB
    subgraph loop["Main loop (repeating)"]
        DL[processDigitalLanes]
        BS[carreraBusService]
        NRF[handleNrfTraffic]
        LED[updateNrfLed / updateModeLed]
    end

    subgraph digital["Digital domain"]
        MAP[NRF → controller mapping]
        IDLE[Idle TX stop policy]
        SNAP[Snapshot commit]
    end

    subgraph bus["Carrera TX"]
        BMP[Frame bitmap build/patch]
        ISR[Timer1 ISR: bit lookup]
    end

    subgraph sync["CU sync"]
        F1[F1 interrupt on D2]
    end

    NRF --> MAP
    MAP --> DL
    DL --> SNAP
    SNAP --> BMP
    BS --> BMP
    F1 --> BMP
    F1 --> ISR
    BMP --> ISR
    ISR --> D4[(D4 CU Data)]
    F1 --> D2[(D2 CU Sync)]
```

### 3.1 Component responsibilities

| Layer | Module(s) | Responsibility |
|-------|-----------|----------------|
| Application loop | `jbs_digi_station_v2.0.ino` | Fixed ordering: digital → bus service → NRF → LEDs |
| Digital domain | `jbs_digital_v1.0.h` | Map pipes to controllers; apply throttle/SW rules; commit TX snapshot |
| NRF radio | `jbs_nrf24_v1.0.h` | Pairing handshake, runtime RX, slot timeouts, race channel |
| CU sync | `jbs_carrera_sync.cpp` | F1 detection, pairing/ack-only bypass, sync loss → TX idle |
| CU transmit | `jbs_carrera_bus.cpp` | 75 ms frame bitmap, Manchester bursts, Timer1 @ 25 µs |
| Optional OLED | `jbs_display.*` | Boot / fault / pair slot line; blink for `SELECT_SLOT_ID` |
| Configuration | `jbs_config.h`, `jbs_helpers.*` | Pins, timeouts, `SELECT_SLOT_ID` |

Slot positions and tick rate are fixed for Tower 2026.

---

## 4. Production data flow

### 4.1 Steady-state racing

```text
Handheld                         Station                           CU
────────                         ───────                           ──
[runtime 1 byte]  ──NRF RX──►  nrfSpeed / nrfButton per pipe
                                 │
                                 ▼
                               syncDigitalBus():
                                 • pipe → controller id (fixed after ACK)
                                 • speed 0–255 → gas 0–15 (deadband)
                                 • SW hold 600 ms for CU program mode
                                 • idle-stop: 30 s gas0+unchanged SW → no burst
                                 │
                                 ▼
                               carreraBusCommitSnapshot()
                                 │
                                 ▼
                               carreraBusService() patches ≤1 slot/frame
                                 │
                                 ▼
                               Timer1 ISR reads bitmap ──Manchester──► Data IN
                               ◄──────── F1 sync ────────────────────  Sync OUT
```

**Key principle:** runtime NRF packets only update **RAM mirrors** (`nrfSpeed`, `nrfButton`). The CU is updated on the next digital loop iteration and subsequent F1-aligned bitmap patches — not inside the NRF receive path.

### 4.2 Controller assignment (production)

On successful `CONNECT_ACK`, pipes receive a **stable controller id** for the session.

**Default (auto):** first free in order R5 → R4 → … → R0:

| Connect order | Controller id |
|---------------|-----------|
| 1st handheld | R5 |
| 2nd | R4 |
| 3rd | R3 |
| 4th | R2 |
| 5th | R1 |
| 6th | R0 |

**Optional (`SELECT_SLOT_ID` + connected OLED):** while the pair window is open, further short CONNECT presses on the station cycle the pending free Carrera ID **6→5→…→1→6** (display blink). The handheld may still `REQ` immediately after the first CONNECT and receives the default first free ID. Relink does not change assignment.

Assignment is **per pipe while `connected`**, not per transient controller id alone. Reconnecting the same handheld keeps its controller if the session slot is preserved.

### 4.3 Throttle and switch semantics (production)

| Input | Station behavior | CU effect |
|-------|------------------|-----------|
| NRF speed 0–127 (mapped to 0–255) | Values ≤15 → gas 0 (trigger deadband) | No acceleration bits |
| Gas > 0 or SW active | Marks user active; transmits bursts | Normal driving / SW=1 |
| Gas 0, SW unchanged ≥ 30 s after user was active | Stops transmitting that controller | Dongle-style stop (saves CU traffic) |
| SW press | SW sent to CU; **held 600 ms** after release | Matches Carrera programming window |
| Before first user input on a controller | No CU TX for that controller | Prevents accidental car coding |

### 4.4 User-active gate

Until the driver moves throttle or presses SW once, the station **does not** send slot bursts for that controller even if the link is up. This mirrors commercial dongle behavior and avoids programming cars unintentionally when a handheld is paired but idle.

---

## 5. CU interface — sync and transmit model

### 5.1 Frame clock

The CU emits a recurring **active-low sync waveform** (~75 ms per frame). The station treats the **falling edge of the first pulse (F1)** as **frame tick 0**.

| Event | Production behavior |
|-------|---------------------|
| F1 arrives | Stop Timer1; force data line LOW; reset tick counter; restart timer after bitmap ready |
| F1 during NRF pairing or ack-only test | Short LOW sync-ack (~200 µs); **no** full frame; **no** tick reset into slot TX |
| No F1 for ~225 ms | TX holds idle HIGH; resumes on next F1 |

A **35 ms lockout** after F1 filters the second pulse of the CU double-burst so only real frame starts reset the tick.

### 5.2 Transmit timeline (one frame)

Fixed **25 µs** ticks; **3000 ticks** = 75 ms nominal frame.

```text
tick 0────7───────slot bursts (6 controllers, fixed start ticks)───────3000────► next F1
      sync-ack   R5/R4/R3/R2/R1/R0 Manchester (~5.25 ms each)      HIGH idle
      200 µs LOW
```

| Region | Ticks | Line level (production) |
|--------|-------|-------------------------|
| Sync-ack | 0–7 | LOW (encoded in bitmap byte 0) |
| Idle before slots | 8 → first slot | HIGH |
| Per-controller burst | 210 ticks each | Preamble + 8 Manchester data bits |
| Post-frame | ≥ 3000 | **HIGH** until next F1 |

**Slot start positions** (25 µs from F1): R0=600, R4=920, R1=1220, R5=1520, R2=1820, R3=2420 — Tower 2026 physical order on the wire.

### 5.3 Bitmap TX pattern (core design decision)

The entire 75 ms waveform is a **bit map** (one bit per tick). A **Timer1 compare ISR** runs every 25 µs and only:

1. Looks up the bit for `gFrameTick`.  
2. Sets the output pin.  
3. Increments the tick.

**All** Manchester construction, slot dirty tracking, and snapshot merging run in **`loop()`** via `carreraBusService()`, patching **at most one controller per call** when the current tick is **before** that slot’s start (safe window). This avoids `cli()` in the hot path and prevents ISR overrun that would shift bursts on the scope.

**Double-buffered snapshot:** `carreraBusCommitSnapshot()` swaps write/read views of throttle, lane-change, and transmit masks without stopping the timer.

### 5.4 NRF SPI scheduling

NRF `available()` / SPI is processed only when `carreraBusIsNrfPollSafe()` is true:

- During sync-ack window (ticks 0–7): **not safe**  
- Inside an active slot burst: **not safe**  
- Pre-slot idle (tick 8–599) or post-frame (tick ≥ 3000): **safe**  
- During NRF pairing: **always safe** (no slot TX)

This couples radio latency to frame geometry instead of masking interrupts.

---

## 6. NRF wireless layer (production)

### 6.1 Channels

| Channel | Purpose |
|---------|---------|
| **100** | Pairing only — both station and handheld must be in connect window |
| **108, 112, 116, 120, 124** | Race/runtime — selected at boot (prefer **116** if quiet) |

One radio ⇒ one listening channel at a time. Runtime **cannot** run while the station listens on 100.

### 6.2 Pairing flow (symmetric CONNECT)

```text
Operator presses CONNECT on station  →  open window (ch 100, CU outputs nulled)
  [optional] further CONNECT         →  blink / cycle free Carrera ID 6→1 (OLED + SELECT_SLOT_ID)
Operator presses CONNECT on handheld  →  CONNECT_REQ
Base  →  CONNECT_OFFER (nonce, raceCh, NRF pipe)
Handheld  →  CONNECT_CONFIRM
Base  →  CONNECT_ACK  →  switch to raceCh, assign Carrera controller, close window after addon wait
```

| Timing rule | Value |
|-------------|-------|
| Max wait for **first** handheld | 30 s |
| After each successful link | +2 s for additional handheld |
| Window closes | 2 s with no new link after last success |
| Extra CONNECT while window open (slot select) | Resets the 30 s timer; cycles free ID |

During the window: **all coupled outputs zeroed**, `carreraBusSetNrfPairingActive(true)` — CU sees sync-ack only. After close: normal slot TX resumes on the race channel.

**Session relink:** a known controller id may fast-relink on the **race** channel without opening ch 100, if the base is not in connect mode.

### 6.3 Runtime packet

One byte per frame from handheld: 7-bit speed + rear/SW in bit 7. Station maps speed to internal 0–255, then digital layer maps to 4-bit gas.

### 6.4 Link supervision

| Mechanism | Production effect |
|-----------|-------------------|
| `NRF_TIMEOUT_MS` (~900 ms) without RX | Slot marked stale; speed zeroed |
| All slots lost | `resetAllOutputsAndSpeeds()` → `digitalResetCuOutputs()`; Tower sync **keeps running** |
| Degraded link detector | May switch race channel or open recovery connect on race ch |

Slot session memory and addon protection allow brief dropouts during multi-handheld pairing without evicting stable peers.

---

## 7. Failsafe and safe states

| Condition | CU TX | Tower sync ISR | NRF |
|-----------|-------|----------------|-----|
| Normal racing | Slot bursts per controller | F1-locked | Race channel RX |
| Pairing window | Sync-ack only | F1 → ack path | Channel 100 |
| All handhelds timeout | All controllers zeroed | Still follows F1 | Race channel |
| CU sync lost > ~2 s | Line idle HIGH | Fault LED blink | Unaffected |
| Boot, before `carreraBusCompleteBoot()` | Disabled | Attached but TX gated | Boot scan only |

**Design rule:** never tear down CU sync to zero outputs — only controller content and transmit masks change. This keeps the CU timebase relationship alive across NRF failures.

---

## 8. Main loop ordering (production)

```text
1. processDigitalLanes()   — read NRF mirrors → controller snapshot → commit (if allowed)
2. carreraBusService()     — rebuild idle bitmap / patch one dirty slot
3. handleNrfTraffic()      — pairing + runtime RX (poll-safe gated)
4. updateNrfLed()          — link / pairing indication
5. updateModeLed()         — CU sync health
```

CONNECT button debounce runs in the same loop. Order ensures **digital state is fresh before** NRF fills the next RX batch, and **bitmap work completes in the gaps** before SPI contends with slot timing.

---

## 9. Physical deployment summary

| Signal | Nano pin | Direction | Notes |
|--------|----------|-----------|-------|
| CU Sync | D2 (INT0) | In | Active-low frame marker |
| CU Data | D4 | Out | Manchester to Data In via ISO1541 |
| NRF CE / CSN | A2 / A3 | Out | Hardware SPI on D11–D13 |
| CONNECT | D6 | In | Pull-up, short press |
| Mode LED | D8 | Out | Solid = sync OK; blink = sync fault |
| NRF LED | D9 | Out | Pairing / link state |

Power: **3.3 V** for NRF module; Nano USB or external 5 V. CU side uses isolation — see `PINOUT.md`.

---

## 10. Non-goals and explicit exclusions

- Analog 132/124 lane PWM (L298N, wired throttles). The solution for this is the JBS Base Station which support both analogue and digital modes.
- Alternate legacy Manchester encodings (not supported).  
- Drift compensation or measured F1→F1 period scaling.  
- On-device EEPROM track mode or calibration UI.  
- Multi-CU or bus mastering — station is a **listener/transmitter** slave to CU sync.

---

## 11. Related documentation

| Document | Audience | Content |
|----------|----------|---------|
| `PINOUT.md` | Builder | Wiring, isolation, NRF hookup |
| `NRF_PROTOCOL.md` | Protocol implementer | Opcodes, channels, pairing edge cases |
| `CARRERA_TX_DEVELOPER.md` | Firmware developer | Bitmap format, tick math, ISR constraints |
| `LICENSE` | Legal | GPLv3 |

---

## 12. Debug and test modes (non-production)

Production firmware ships with `JBS_CFG_DEBUG_MODE false` in `jbs_debug_config.h`. When enabled, optional paths include:

| Flag | Brief purpose |
|------|----------------|
| `DEBUG_DIGITAL` / `DEBUG_NRF` / … | Serial tracing per subsystem |
| `CARRERA_TICK_TEST` | Fixed bit pattern on all six slots; NRF works but **no** handheld gas to CU |
| `CARRERA_ACK_ONLY` | Scope: sync-ack pulse only |
| `CARRERA_SIM_MODE` | Simulated throttle cycle on CU without NRF |
| `DEBUG_SPI_MONITOR` | Listen-only on D2, no D4 drive |
| `CHANNELS_UNDER_TEST == 10` | Scope test firing all slot positions |

These modes exist for bench validation and must not be enabled on a live track with coded cars unless the operator understands CU programming implications.

---

*Document version aligns with firmware stamp in `jbs_version.h`.*
