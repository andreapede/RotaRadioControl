# RotaRadioControl

A physical rotary knob and circular touchscreen HMI controller with **real-time Spectrum & Waterfall display**, created by **IZ0TWS** on the **Elecrow CrowPanel 2.1" ESP32-S3 Rotary Display** (480×480 IPS), designed to control a remote **Icom IC-7300** transceiver through a local **`wfview`** client on Windows.

## Key Features

- **Dual VFO Tuning** with selectable tuning step (`10 Hz`, `100 Hz`, `1 kHz`, `10 kHz`):
  - Physical rotary encoder read via ESP32-S3 hardware `PCNT` (zero missed detents).
  - Circular capacitive touch ring along the outer screen perimeter (`r = 195..240 px`).
- **Dedicated Hardware PTT Hold**: pressing the physical rotary knob (`PCF8574 P5`) is exclusively bound to Transmit (PTT Hold), with a red ON AIR bezel indicator, TX Power meter, and a bridge-side safety watchdog.
- **Central Spectrum & Waterfall**: live Icom CI-V `0x27 0x00` scope stream forwarded by `wfview` (Virtual Serial Port via `com0com`), downsampled by the bridge and rendered on an RGB565 `lv_canvas` in PSRAM (with tap-to-tune support).
- **Full IC-7300 Control**: VFO A/B, radial band selector (`160m`–`6m`), operating modes (`LSB/USB/CW/AM/FM/RTTY/DATA`), analog levels (`AF`, `RF`, `SQL`, `PWR`), and arc S-Meter / TX Power meter.
- **Dual-Transport Link**: **USB Serial (priority)** for low-latency data + power over a single cable, with automatic **Wi-Fi TCP fallback**.

## Repository Structure

```text
RotaRadioControl/
├── bridge/         # Windows Python asyncio bridge (wfview CI-V / rigctld <-> ESP32)
├── firmware/       # Native ESP-IDF + LVGL firmware for CrowPanel 2.1" ESP32-S3
└── docs/           # Technical architecture and protocol documentation
```

## Documentation

- **[Technical Architecture](docs/ARCHITECTURE.md)** — System diagram, binary framing protocol, and development roadmap.
- **[CrowPanel 2.1" Hardware Reference](docs/hardware/CROWPANEL_21_REFERENCE.md)** — Full pinout, PCF8574 boot sequence, ST7701 timings, CST826/BGR quirks, and official Elecrow datasheet links.
- **[ESP-IDF & LVGL Graphics Guide](docs/graphics/ESP_IDF_LVGL_GUIDE.md)** — RGB LCD anti-tearing & bounce buffers, PSRAM `sdkconfig`, `lv_canvas` waterfall pipeline, `lv_arc`, and polar touch ring design.
- **[`wfview` Integration Guide](docs/wfview/WFVIEW_INTEGRATION.md)** — Remote IC-7300 menu settings, Virtual Serial (`com0com`), TCP Server CI-V, and `rigctld` (`:4533`) configuration.
- **[IC-7300 CI-V & `0x27` Scope Protocol](docs/wfview/IC7300_CIV_PROTOCOL.md)** — CI-V framing, BCD encoding, command table, and 11-division / single-packet `0x27 0x00` spectrum format.

## Credits & Acknowledgments

- **[wfview](https://wfview.org/)** — Full credit and gratitude go to the **wfview** developers and community for creating and maintaining the open-source remote transceiver control software that makes remote operation of Icom radios (and external control via Virtual Serial CI-V and `rigctld`) possible. *RotaRadioControl is an independent companion hardware/software project and is not a fork of or officially affiliated with wfview.*
- **[ESP-IDF](https://github.com/espressif/esp-idf)** & **[LVGL](https://lvgl.io/)** — Embedded framework and circular UI graphics stack powering the ESP32-S3 firmware.
- **[Elecrow CrowPanel 2.1" Rotary Display](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen)** — Open hardware documentation and schematics for the 480×480 ESP32-S3 rotary HMI module.
