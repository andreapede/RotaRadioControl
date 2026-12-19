# `wfview` Integration Reference (Windows Client & Remote IC-7300)

Key sections of the official **[wfview](https://wfview.org/)** documentation and architecture relevant to running **RotaRadioControl** against a remote **Icom IC-7300**.

> *Full credit goes to the `wfview` developers and community. RotaRadioControl is an independent companion project that communicates exclusively through `wfview`'s standard external control interfaces.*

## 1. Official `wfview` Resources & Source References

- **Official User Manual:** [wfview.org/wfview-user-manual/](https://wfview.org/wfview-user-manual/)
- **Source Code Repository:** [gitlab.com/eliggett/wfview](https://gitlab.com/eliggett/wfview)
- **Community Support Forum:** [forum.wfview.org](https://forum.wfview.org/)

### Relevant Source Classes in `eliggett/wfview` (Technical Reference)
| File in `wfview` Repo | Why It Matters for RotaRadioControl |
| :--- | :--- |
| `icomcommander.cpp` | Authoritative reference for Icom CI-V command parsing, polling, and `0x27 0x00` spectrum/waterfall reassembly |
| `tcpserver.cpp` | Raw CI-V TCP Server Port implementation (including scope packet splitting/formatting for external apps) |
| `rigctld.cpp` | Built-in Hamlib `rigctld` emulator (`:4533`) command coverage and internal caching |
| `rigidentities.h` | IC-7300 capability table, default CI-V address (`0x94`), and spectrum geometry (`475` bins, max amplitude `160`) |
| `tciserver.cpp` | Expert Electronics TCI WebSocket server (optional future reference) |

---

## 2. Remote Station Prerequisites (IC-7300 + `wfview` Server)

Refer to **Getting Started → IC-7300 Setup Guide** and **Built-in Server / Headless `wfserver`** in the `wfview` User Manual.

### Mandatory Icom IC-7300 Menu Settings (`SET → Connectors → CI-V`)
| IC-7300 Menu Setting | Required Value | Reason |
| :--- | :--- | :--- |
| **CI-V Baud Rate** | `115200` (for USB) | Required for smooth high-speed `0x27` spectrum/waterfall streaming |
| **CI-V Address** | `94h` (`0x94`, default) | Must match `civ_radio_addr` in `bridge/config.toml` |
| **CI-V Transceive** | **`ON`** | Required so the radio pushes automatic frequency/mode/scope updates; if disabled, waterfall and live tracking stop |
| **CI-V USB Port** | **`Unlink from [REMOTE]`** | Enables `115200` baud over the USB virtual COM port independently of the 3.5 mm REMOTE jack |
| **CI-V USB Baud Rate** | **`115200`** | High-speed USB CI-V rate for waterfall throughput |
| **CI-V USB Echo Back** | `OFF` (recommended) | Avoids unnecessary bus echo on USB-connected server hosts |

> [!WARNING]
> Some third-party CAT programs (e.g., OmniRig or legacy loggers) automatically send commands to turn **CI-V Transceive OFF** when connecting. Never share the physical radio COM port directly; always route external programs through `wfview`'s External Control interfaces.

### Remote Server Modes
- **Full `wfview` Server** or **Headless `wfserver`** (e.g., on a Raspberry Pi or remote PC connected to the IC-7300 via USB): bridges USB CI-V + full-duplex audio + `0x27` waterfall stream over LAN/Internet to the local Windows `wfview` client.

---

## 3. Local Windows `wfview` Client — External Control Interfaces

All interfaces below are configured inside the local Windows `wfview` client under **`Settings → External Control`**. Always launch `wfview` and confirm it is connected to the remote radio **before** starting `bridge/run_bridge.py`.

### Comparison of External Control Modes

| Interface in `wfview` | Spectrum / Waterfall (`0x27`) | Multiple Clients | Windows Driver Required | Bridge Support |
| :--- | :--- | :--- | :--- | :--- |
| **Virtual Serial Port (CI-V)** | **Yes** (full raw CI-V) | No (1 client per port) | Yes (`com0com` / VSPE) | **Supported (`backend = "civ"`)** |
| **TCP Server Port (Raw CI-V)** | **Yes** (raw CI-V + scope option) | Single/TCP socket | **None** (native localhost TCP) | **Planned enhancement** |
| **Built-in `rigctld` (`:4533`)** | No (CAT control & meters only) | **Yes** (multi-client + cache) | **None** (native localhost TCP) | **Supported (`backend = "rigctld"`)** |
| **TCI Server** | Audio / CAT via TCI | Yes | None | Not currently used |

### A. Virtual Serial Port (CI-V over `com0com`) — Primary Phase 1 Mode
Used when `backend = "civ"` in [`bridge/config.toml`](../../bridge/config.toml):

1. Install a **signed** virtual null-modem loopback driver on Windows:
   - **`com0com`** (FOSS): use a signed build (e.g., SourceForge `3.0.0.0-i386-and-x64-signed.zip` or Pete Batard's signed `2.2.2.0` package). Note that Windows 11 with **Secure Boot** enabled may reject older test/expired signatures with Device Manager Code 52; alternatives include **VSPE** (Eterlogic) or **VSPD** (Eltima).
2. Create a paired virtual COM loopback, e.g., **`COM10 ↔ COM11`**.
3. In `wfview` → **`Settings → External Control → Virtual Serial Port`**:
   - Select **`COM10`** (one end of the pair) at `115200` baud.
4. In `bridge/config.toml`:
   ```toml
   [wfview]
   backend = "civ"
   civ_port = "COM11"
   civ_baud = 115200
   civ_radio_addr = 0x94
   civ_ctrl_addr = 0xE0
   civ_enable_scope = true
   ```
5. Verify with `python bridge/probe_wfview.py`.

### B. Native TCP Server Port (Raw CI-V, Driverless Alternative)
Under **`Settings → External Control → TCP Server Port`**, `wfview` can expose raw CI-V traffic over a plain TCP socket on `127.0.0.1:<port>` (set to `0` to disable; originally added for N1MM+ and RUMLogNG).

- `wfview` includes an option to format/split scope packets on this TCP port to match standard serial CI-V framing, meaning the exact same CI-V parser (`civ_codec.py` + `scope_processor.py`) can consume both control and `0x27` spectrum data over localhost TCP **without installing `com0com` on Windows 11**.

### C. Built-in `rigctld` Server (Hamlib NET Fallback)
Under **`Settings → External Control`**:
1. Check **Enable RigCtld**.
2. Keep the default port **`4533`** (chosen by `wfview` to avoid colliding with standard Hamlib/Flrig on `4532`).
3. Set `backend = "rigctld"` in `bridge/config.toml`:
   - Provides VFO frequency, mode, PTT, S-Meter, and analog levels (`AF`, `RF`, `SQL`, `PWR`) with internal caching and multi-client support (so WSJT-X / logging software can share `wfview` simultaneously).
   - Does **not** stream `0x27` spectrum/waterfall frames.

---

## 4. Spectrum & Waterfall Behavior in `wfview`

Relevant sections from **User Interface → Spectrum & Waterfall**:

- **Scope Modes:**
  - `Center` (`0x00`) / `Scroll-C` (`0x02`): Display is centered on the current VFO frequency; `span` is symmetric around VFO (ideal for RotaRadioControl's tap-to-tune calculation).
  - `Fixed` (`0x01`) / `Scroll-F` (`0x03`): Display spans between explicit lower and upper edge frequencies.
- **Interaction Alignment:** In `wfview`, double-clicking the spectrum tunes directly to that frequency and scrolling tunes by step. RotaRadioControl mirrors this ergonomics with its central **tap-to-tune** canvas, physical **PCNT rotary knob**, and outer **capacitive touch ring**.

---

## 5. Quick Troubleshooting Checklist

1. **No response on Virtual Serial Port:** Confirm `wfview` is connected to the rig first, verify the two COM ends of `com0com` are distinct (`COM10` in `wfview`, `COM11` in the bridge), and ensure no other app has opened `COM11`.
2. **Control works, but no Waterfall (`0x27`):**
   - Check that **CI-V Transceive = ON** and **CI-V USB Baud Rate = 115200** on the remote IC-7300.
   - Verify `civ_enable_scope = true` in `bridge/config.toml` (sends `0x27 0x10 01` and `0x27 0x11 01`).
   - Confirm `wfview` itself is displaying a moving waterfall on screen.
3. **Windows 11 `com0com` Code 52 Error:** Either install a WHQL/validly signed virtual serial driver (e.g., VSPE) or use `wfview`'s built-in **TCP Server Port** / **`rigctld` (`:4533`)**.
