# Icom IC-7300 CI-V Protocol & `0x27` Spectrum Scope Reference

Concise protocol reference for the subset of Icom CI-V commands used by the RotaRadioControl Python bridge ([`bridge/rotaradio_bridge/civ_codec.py`](../../bridge/rotaradio_bridge/civ_codec.py) and [`bridge/rotaradio_bridge/scope_processor.py`](../../bridge/rotaradio_bridge/scope_processor.py)).

## 1. Official Reference

- **Icom IC-7300 Full Manual (Section 19 — Control Command / CI-V):** Download the official English Full Manual PDF from [Icom Global Support](https://www.icomjapan.com/support/) by searching **`IC-7300`**.

---

## 2. CI-V Frame Format & Addressing

Every CI-V message is an asynchronous binary frame delimited by two preamble bytes (`0xFE 0xFE`) and an end-of-message byte (`0xFD`):

```text
[ 0xFE ] [ 0xFE ] [ To Addr (1B) ] [ From Addr (1B) ] [ Cmd (1B) ] [ Subcmd / Data (0..N B) ] [ 0xFD ]
```

| Field / Code | Value | Meaning |
| :--- | :--- | :--- |
| Preamble | `0xFE 0xFE` | Frame start (extra leading `0xFE` bytes may appear on busy buses and should be skipped) |
| End of Message (EOM) | `0xFD` | Frame terminator |
| Default IC-7300 Address | `0x94` | Transceiver CI-V address (`94h`) |
| Default Controller Address | `0xE0` | PC / Bridge address |
| Broadcast / Transceive | `0x00` | Unsolicited frames emitted by radio when `CI-V Transceive = ON` |
| `OK` / `NG` Reply | `0xFB` / `0xFA` | Command accepted / rejected |

---

## 3. BCD Encoding Rules

Icom CI-V encodes numeric values in **Binary-Coded Decimal (BCD)** with two distinct byte orders:

1. **Frequency (5 bytes, LSB-first BCD, 1 Hz resolution):**
   - Byte 0: `10 Hz` (high nibble) | `1 Hz` (low nibble)
   - Byte 1: `1 kHz` | `100 Hz`
   - Byte 2: `100 kHz` | `10 kHz`
   - Byte 3: `10 MHz` | `1 MHz`
   - Byte 4: `1 GHz` | `100 MHz`
   - *Example:* `14.074000 MHz` (`0014074000 Hz`) → `00 40 07 14 00`.

2. **Analog Levels & Meters (2 bytes, Big-Endian BCD, `0000`–`0255`):**
   - *Example:* Raw `255` (100%) → `0x02 0x55`; Raw `128` (~50%) → `0x01 0x28`; Raw `0` → `0x00 0x00`.

3. **Scope Division Counters (1 byte BCD):**
   - *Example:* Division `11` is transmitted as `0x11` (NOT `0x0B`), decoded as `((b >> 4) * 10) + (b & 0x0F)`.

---

## 4. Control & Telemetry Command Table (IC-7300)

| Function | Read Command | Write Command | Data Format / Notes |
| :--- | :--- | :--- | :--- |
| **Operating Frequency** | `0x03` | `0x05 <5B BCD>` | Also broadcast spontaneously as `0x00 <5B BCD>` |
| **Operating Mode & Filter** | `0x04` | `0x06 <mode> <filt>` | `00`=LSB, `01`=USB, `02`=AM, `03`=CW, `04`=RTTY, `05`=FM, `07`=CW-R, `08`=RTTY-R; `filt`=`01..03` (also broadcast as `0x01`) |
| **DATA Mode Toggle** | `0x1A 0x06` | `0x1A 0x06 <on> <filt>` | `on`: `00`=OFF, `01`=ON; `filt`: `01..03` (`00` when OFF) |
| **VFO Selection** | — | `0x07 <subcmd>` | `0x00`=VFO A, `0x01`=VFO B, `0xB0`=Swap A/B |
| **PTT (Transmit / Receive)** | `0x1C 0x00` | `0x1C 0x00 <tx>` | `0x00`=RX, `0x01`=TX (**Dedicated PTT Hold** + bridge watchdog) |
| **AF Gain** | `0x14 0x01` | `0x14 0x01 <2B BCD>` | `0000`..`0255` (0–100%) |
| **RF Gain** | `0x14 0x02` | `0x14 0x02 <2B BCD>` | `0000`..`0255` (0–100%) |
| **Squelch (SQL)** | `0x14 0x03` | `0x14 0x03 <2B BCD>` | `0000`..`0255` (0–100%) |
| **RF Power (PWR)** | `0x14 0x0A` | `0x14 0x0A <2B BCD>` | `0000`..`0255` (0–100%) |
| **S-Meter Level** | `0x15 0x02` | — | `0000`..`0241` (`0120` ≈ S9, `0241` ≈ S9+60 dB) |
| **RF Power Output Meter (Po)** | `0x15 0x11` | — | `0000`..`0213` (0–100% TX power) |
| **SWR Meter** | `0x15 0x12` | — | `0000`..`0255` (`0000`=1.0, `0048`=1.5, `0080`=2.0, `0120`=3.0) |

---

## 5. Spectrum Scope Protocol (`0x27`)

### Prerequisites to Stream Scope Data
Before the IC-7300 outputs waveform frames, two commands must be enabled (handled automatically by `cmd_enable_scope(True)`):
- **`0x27 0x10 0x01`** — Scope ON/OFF status → `ON`
- **`0x27 0x11 0x01`** — Scope CI-V data output → `ON`

Useful related scope commands:
- **`0x27 0x14 0x00 <mode>`** — Scope mode (`00`=Center, `01`=Fixed, `02`=Scroll-C, `03`=Scroll-F)
- **`0x27 0x15 0x00 <5B BCD>`** — Center-mode half-span (e.g., `25 kHz` → total span `50 kHz`)
- **`0x27 0x19 0x00 <2B BCD> <sign>`** — Reference level adjustment

### `0x27 0x00` Waveform Data Framing

The radio transmits each sweep as **475 amplitude samples** (each byte `0x00..0xA0`, i.e., `0..160`). Depending on the transport, a sweep arrives either as:
- **11 divisions (`div = 0x01..0x11`, `div_max = 0x11`)** over USB/Virtual Serial (`~50 bytes` per chunk in divisions `2..11`, header only in division `1`), **or**
- **1 single division (`div = 0x01`, `div_max = 0x01`)** when delivered as a single LAN/network packet (header + all `475` bytes in one frame).

#### Division 1 Layout (`data[]` after `cmd = 0x27`)

| Offset in `data` | Length | Field | Values / Description |
| :--- | :--- | :--- | :--- |
| `0` | 1 B | Subcommand | `0x00` (Waveform data) |
| `1` | 1 B | Scope ID | `0x00` (Main scope on IC-7300) |
| `2` | 1 B | Division Number (`div`) | BCD `0x01`..`0x11` (1..11) |
| `3` | 1 B | Max Divisions (`div_max`) | BCD `0x11` (11 over serial) or `0x01` (1 over LAN) |
| `4` | 1 B | Scope Mode | `0x00`=Center, `0x01`=Fixed, `0x02`=Scroll-C, `0x03`=Scroll-F |
| `5..9` | 5 B | Frequency 1 (BCD) | Center frequency (Center/Scroll-C) or Lower edge (Fixed/Scroll-F) |
| `10..14` | 5 B | Frequency 2 (BCD) | **Half-span** in Hz (Center/Scroll-C → `total_span = 2 × f2`) or Upper edge (Fixed/Scroll-F → `total_span = f2 - f1`) |
| `15` | 1 B | Out-of-Range Flag | `0x00`=In range, `0x01`=Out of range (waveform omitted) |
| `16..` | 0 or 475 B | Waveform Bytes | Empty on standard 11-chunk USB div 1; contains full 475-byte sweep on single-packet div `1/1` |

#### Divisions 2..11 Layout (`data[]` after `cmd = 0x27`)

| Offset in `data` | Length | Field | Values / Description |
| :--- | :--- | :--- | :--- |
| `0` | 1 B | Subcommand | `0x00` |
| `1` | 1 B | Scope ID | `0x00` |
| `2` | 1 B | Division Number (`div`) | BCD `0x02`..`0x11` |
| `3` | 1 B | Max Divisions (`div_max`) | BCD `0x11` |
| `4..` | ~47–50 B | Waveform Chunk | Concatenated across divs `2..11` to reconstruct all **475 bytes** (`0..160`) |

### Bridge Downsampling Pipeline (`scope_processor.py`)
1. Reassemble all divisions until `div == div_max` (`475` raw bins, `0..160`).
2. Throttle emission to `max_fps = 15` (`~66.7 ms` minimum interval).
3. Apply **peak-preserving max-pooling** from `475` bins down to **`288` px** (`target_bins`) so narrow CW/FT8 peaks are never blurred away, and scale `0..160` → `0..255`.
4. Wrap into a RotaRadio binary `FRAME_TYPE_SCOPE` (`0x02`) packet (`[flags 1B][span_khz 2B LE][288B bins]`, `~4.5 KB/s` at 15 FPS) with CRC-8 (`poly = 0x07`).
