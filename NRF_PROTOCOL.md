# JBS NRF24 Protocol (v1)

## Channels

| Channel | Name | Use |
|---------|------|-----|
| **100** | `PAIR_CHANNEL` | NRF Connect handshake only (station + handheld in connect mode) |
| **116** | `RACE_CHANNEL` (default) | Runtime: throttle, brake, heartbeat, session relink |
| **108, 112, 120, 124** | `RACE_CHANNEL` (alternate) | Same as 116; chosen via boot scan if 116 is busy |

**Hardware limit:** one NRF24 radio = one channel at a time.

## Station NRF scan (boot only)

Fixed race channel order: **108 → 112 → 116 → 120 → 124**.

1. Per channel: **multiple listen passes** (RPD + RX); dwell as needed per channel.
2. **Prefer 116** if free.
3. Else **first free** channel in the list.
4. All busy → fallback (alternate after 116).

**No** periodic scan on channel 100 during runtime (multiple bases nearby → wrong pairing).

## Symmetric CONNECT (button order does not matter)

- Station on channel **100** only after **CONNECT button** (connect window).
- Handheld on channel **100** in `NRF_MODE`.
- **Both** must press CONNECT within overlapping windows (max 30 s for first HH; station timer resets on first `CONNECT_REQ`).
- No background listening on 100 without CONNECT on that station.

## Risk to existing links during NRF Connect

| Risk | Severity | Cause |
|------|----------|-------|
| Loss of **runtime** RX | **High / certain** | Station listens on 100; linked handhelds transmit on race channel |
| Slot timeout in station | Medium | No runtime → `lastSeen` ages (mitigation: hold timeouts during connect window) |
| Stale throttle on CU | **Critical** if not mitigated | Handheld keeps sending gas; station does not hear it but old CU bursts may persist |

**Linked handhelds cannot race reliably while the station is in NRF Connect.**

### Mitigation (required)

1. On connect window open: **zero all controller outputs** on the CU path (`digitalResetCuOutputs` / pairing mode).
2. During connect window: **do not** apply runtime packets (station on wrong channel).
3. After window closes: station returns to `RACE_CHANNEL`; runtime resumes.

### Expected interruption (no driving on track)

**Normal:** time until **first** handheld pairs + **2 s** (extended by **2 s** per additional handheld that pairs in that period).

| Phase | Duration |
|-------|----------|
| Wait for **first** pairing | Variable (typically a few seconds) |
| Absolute **max** wait for first pairing | **30 s** — then window closes with no link |
| After each successful pairing | **+2 s** for next handheld |
| Window closes | 2 s with no new pairing after the last |

**Not** the default: 30 s per connect session. The 30 s cap applies only when the **first** handheld never arrives.

Example: HH1 pairs at 4 s → 2 s more for HH2 → HH2 at 1 s → 2 s more for HH3 → no HH3 → window closes. Total interruption ≈ **7 s**, not 30 s.

**Add-on:** HH2 may press CONNECT before the station; once **this** station opens CONNECT, it picks up REQ (30 s max resets on first `CONNECT_REQ`). Handheld resets timeout on OFFER/REJECT/ACK.

## Who may use Connect mode?

- **Station:** channel 100 only with CONNECT button; at most one intended station per room (boot scan separates **race** channels, not pair).
- **Handheld:** only in `NRF_MODE` (short CONNECT press) on channel 100.
- **Session relink** (known peer, station not in connect): on **race channel**, no handshake on 100.

## Packets (CRC8 XOR over preceding bytes)

| Opcode | Name | Direction | Payload |
|--------|------|-----------|---------|
| `0xA1` | `CONNECT_REQ` | HH → Station | `[id, crc]` |
| `0xA2` | `CONNECT_OFFER` | Station → HH | `[nonce, raceCh, slot, crc]` |
| `0xA3` | `CONNECT_CONFIRM` | HH → Station | `[id, nonce, crc]` |
| `0xA4` | `CONNECT_ACK` | Station → HH | `[id, slot, raceCh, pipe, crc]` |
| `0xA5` | `CONNECT_REJECT` | Station → HH | `[id, crc]` |
| `0xB1` | `HEARTBEAT` | HH → Station | `[id, crc]` |
| (1 byte) | Runtime | HH → Station | `[speed7 \| 0x80 if rear]` |

## Handshake (new link or reconnect via Connect)

```text
Handheld (ch 100)                    Station (ch 100)
      | CONNECT_REQ [id]  ---------------->|
      |<---------------- CONNECT_OFFER [nonce, raceCh, slot]
      |                  or CONNECT_REJECT [id]
      | CONNECT_CONFIRM [id, nonce] ---->|
      |<---------------- CONNECT_ACK [id, slot, raceCh, pipe]
      |  (both switch to raceCh; window closes after addon wait)
```

### Controller ID

- Handheld stores `id` in EEPROM (1…254).
- Station **accepts** if `id` is known in session or a free slot is available.
- Station **rejects** (`CONNECT_REJECT`) for invalid id (0/255) or no free slot.
- Handheld generates new id → EEPROM → `CONNECT_REQ` again.

### Connect window (station)

1. Open: channel **100**, coupled controller outputs → **0** on CU.
2. Wait for **first** handshake (variable; **max 30 s** then timeout).
3. Each successful pairing: start **2 s** addon wait (timer **resets** on each new pairing).
4. Close on: addon timeout (2 s without extra HH) **or** first-pairing timeout (30 s with no HH).
5. Return to **race channel**; LED stops blinking; driving resumes.

## Session relink (outside Connect window)

- Handheld on stored `raceCh` + pipe.
- `CONNECT_REQ` → station recognizes `id` → direct `CONNECT_ACK` (no OFFER).
- No interruption of other active handhelds (station stays on race channel).

## Slots

- 6 slots (pipes `ABCDABCD01` … `06`).
- On Digi Station: each slot maps to a Carrera controller id (R5…R0 assignment order on first connect).
