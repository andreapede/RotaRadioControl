# RotaRadioControl

A physical rotary knob and circular touchscreen HMI controller with **real-time Spectrum & Waterfall display**, created by **IZ0TWS** on the **Elecrow CrowPanel 2.1" ESP32-S3 Rotary Display** (480×480 IPS), designed to control a remote **Icom IC-7300** transceiver through a local **`wfview`** client on Windows.

<p align="center">
  <img src="docs/images/hardware_stand.png" alt="RotaRadioControl running on CrowPanel 2.1&quot; with 3D-printed desk stand" width="420">
</p>

## Key Features

- **Intuitive Dual-Ring Control** with selectable tuning step (`10 Hz`, `100 Hz`, `1 kHz`, `10 kHz`):
  - **Hardware rotary bezel (`EC28A` / `PCNT`)**: switches cleanly between the 6 HMI screens.
  - **Outer capacitive touch ring (`r = 195..240 px`)**: tunes the active screen's value (VFO frequency with amber highlighted digit & rotating bezel ticks, analog levels, band, or mode).
- **Touch Shortcuts**: quick-tap the **MHz digits** to jump straight to the band selector; quick-tap the `MODE` pill to cycle the daily modes `USB → LSB → CW`; **long-press `MODE`** to open the full mode selector (`LSB/USB/CW/AM/FM/RTTY/DATA`); on the Band screen, **tap the selected band centre** to return to the main VFO screen.
- **Smart Split**: quick-tap `SPLIT` to toggle it; **long-press `SPLIT`** to engage it or reset the VFO difference (`Tx = Rx + 3 kHz` standard offset); **tap the amber Tx line** to invert `Rx`/`Tx` (same as the A/B pill). The amber Tx line shows the **absolute Tx frequency together with the live split offset** (e.g. `TX 14.077.000  +3.0 kHz`), so the spread is always readable at a glance while `Tx` stays an absolute frequency.
- **TX-Tune mode**: **long-press the amber Tx line** (with split on) to enter TX tuning — the touch ring now edits the **absolute Tx frequency** while `Rx` stays put; the big readout shows `Tx` (step digit highlighted), the side line shows the fixed `Rx` plus the live offset, and the badge turns amber `TX-TUNE`. Exit by long-pressing again, changing page, swapping A/B, toggling split off, or keying PTT.
- **Spectrum Zoom**: **long-press anywhere on the waterfall** to cycle the displayed span through `±5 → ±10 → ±25 → ±50 → ±100 kHz` (wraps around); a small chip at the top-right of the scope shows the current half-span. The zoom is deliberately independent from the tuning step (like on a real radio).
- **Dedicated Hardware PTT Hold**: pressing the physical rotary knob (`PCF8574 P5`) is exclusively bound to Transmit (PTT Hold), with a red ON AIR bezel indicator, TX Power meter, and a bridge-side safety watchdog. When `SPLIT` is active during TX, the main VFO readout switches to the **Tx frequency highlighted in red** (with `RX` + offset on the secondary line and `ON AIR | SPLIT` badge).
- **Central Spectrum & Waterfall**: live Icom CI-V `0x27 0x00` scope stream forwarded by `wfview` (Virtual Serial Port via `com0com`), downsampled by the bridge and rendered on an RGB565 `lv_canvas` in PSRAM.
- **Full IC-7300 Control**: VFO A/B swap — the graphic bezel ring, its rotating ticks and the `A/B` button all change colour with the active VFO (cyan family for **A**, violet for **B**) so the tuned VFO is obvious at a glance — **SPLIT** with TX frequency line, **LOCK**, radial band selector (`160m`–`6m`) with automatic band tracking while tuning, operating modes (`LSB/USB/CW/AM/FM/RTTY/DATA`, quick-tap `MODE` to cycle `USB/LSB/CW`, long-press for the full selector), analog levels (`AF`, `RF`, `SQL`, `PWR`), a **COND & FUNC** page (`P.AMP`, `ATT −10/−20/−30 dB`, `NB`, `NR`, `COMP`), and an arc S-Meter with real S-units (`S0`–`S9`, `S9+10`–`S9+40`) that becomes a TX power meter on PTT.
- **Dual-Transport Link**: **USB Serial (priority)** for low-latency data + power over a single cable, with automatic **Wi-Fi TCP fallback**.

## Current HMI Screens (480×480 Round)

| VFO & Scope | Levels (AF / RF / SQL / PWR) | Band Selector (IARU Region 1) |
| :---: | :---: | :---: |
| ![VFO & Scope](docs/images/screen_01_vfo_scope.png) | ![Levels](docs/images/screen_02_levels.png) | ![Band Selector](docs/images/screen_03_band.png) |
| Thick bezel with rotating ticks (density scales with step; cyan for VFO A, violet for VFO B), amber highlighted digit, `A/B`·`MODE`·`STEP`·`SPLIT` quick pills, S-Meter arc with S-units & PSRAM waterfall. | Circular arc slider and quick-select pills for `AF`, `RF`, `SQL`, and `PWR`. | Radial `160m`–`6m` wheel with active band and frequency limits at center (tap the centre to return to VFO). |

| Mode & Tuning Step | Cond & Func (P.AMP / ATT / NB / NR / COMP / LOCK) | Link & Diagnostics |
| :---: | :---: | :---: |
| ![Mode & Step](docs/images/screen_04_mode_step.png) | ![Cond & Func](docs/images/screen_05_cond.png) | ![Link & Diagnostics](docs/images/screen_06_link.png) |
| Direct selection for `LSB/USB/CW/AM/FM/RTTY/DATA` and tuning step (`10 Hz`–`10 kHz`). | Tap to select, ring to cycle: preamp, attenuator, noise blanker, noise reducer, compressor and panel lock. | Bridge/Wi-Fi status, free PSRAM, `PCNT`/touch ring counters, PTT / SPLIT / LOCK state. |

### TX-Tune Mode (Split)

| TX-Tune (long-press the amber Tx line) |
| :---: |
| ![TX-Tune Mode](docs/images/screen_07_tx_tune.png) |
| With `SPLIT` on, **long-press the amber Tx line** to enter TX-tune: the touch ring edits the **absolute Tx frequency** (big readout, step digit in amber) while `Rx` stays fixed on the side line with the live offset; the badge turns amber `TX-TUNE`. |

## Repository Structure

```text
RotaRadioControl/
├── bridge/         # Windows Python asyncio bridge (wfview CI-V / rigctld <-> ESP32)
├── firmware/       # Native ESP-IDF + LVGL firmware for CrowPanel 2.1" ESP32-S3
├── enclosure/      # 3D-printable desk stand & extension STL files for CrowPanel 2.1"
└── docs/           # Technical architecture and protocol documentation
```

## Documentation

- **[Technical Architecture](docs/ARCHITECTURE.md)** — System diagram, binary framing protocol, and development roadmap.
- **[CrowPanel 2.1" Hardware Reference](docs/hardware/CROWPANEL_21_REFERENCE.md)** — Full pinout, PCF8574 boot sequence, ST7701 timings, CST826/BGR quirks, and official Elecrow datasheet links.
- **[ESP-IDF & LVGL Graphics Guide](docs/graphics/ESP_IDF_LVGL_GUIDE.md)** — RGB LCD anti-tearing & bounce buffers, PSRAM `sdkconfig`, `lv_canvas` waterfall pipeline, `lv_arc`, and polar touch ring design.
- **[`wfview` Integration Guide](docs/wfview/WFVIEW_INTEGRATION.md)** — Remote IC-7300 menu settings, Virtual Serial (`com0com`), TCP Server CI-V, and `rigctld` (`:4533`) configuration.
- **[IC-7300 CI-V & `0x27` Scope Protocol](docs/wfview/IC7300_CIV_PROTOCOL.md)** — CI-V framing, BCD encoding, command table, and 11-division / single-packet `0x27 0x00` spectrum format.
- **[3D-Printable Desk Stand](enclosure/README.md)** — Two-piece desk stand & base extension STLs for the CrowPanel 2.1" (also available on **[Printables](https://www.printables.com/model/1973765-desk-stand-base-extension-for-elecrow-crowpanel-21)**).

## Credits & Acknowledgments

- **[wfview](https://wfview.org/)** — Full credit and gratitude go to the **wfview** developers and community for creating and maintaining the open-source remote transceiver control software that makes remote operation of Icom radios (and external control via Virtual Serial CI-V and `rigctld`) possible. *RotaRadioControl is an independent companion hardware/software project and is not a fork of or officially affiliated with wfview.*
- **[ESP-IDF](https://github.com/espressif/esp-idf)** & **[LVGL](https://lvgl.io/)** — Embedded framework and circular UI graphics stack powering the ESP32-S3 firmware.
- **[Elecrow CrowPanel 2.1" Rotary Display](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen)** — Open hardware documentation and schematics for the 480×480 ESP32-S3 rotary HMI module.
