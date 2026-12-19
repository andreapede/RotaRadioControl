# RotaRadioControl — Technical Architecture

Physical rotary knob and circular touchscreen HMI controller based on the **Elecrow CrowPanel 2.1" ESP32-S3 Rotary Display** (480×480 IPS) to control a remote **Icom IC-7300** through a local **`wfview`** client running on Windows.

## 1. System Architecture

To obtain both full transceiver control (frequency, mode, VFO, PTT, S-Meter, AF/RF Gain, SQL, RF Power) and the **real-time Spectrum/Waterfall stream** (`0x27 0x00`), the primary interface to `wfview` (in Windows client mode) is its **Virtual Serial Port (CI-V)** via a `com0com` virtual port pair at `115200` baud (with `wfview`'s native **TCP Server Port** as a driverless raw CI-V alternative). The bridge also supports `wfview`'s built-in `rigctld` server (`127.0.0.1:4533`) as a lightweight fallback mode (without waterfall).

```mermaid
flowchart LR
    subgraph Remote["Remote Station"]
        RIG["Icom IC-7300"] <--> WFS["wfview Server"]
    end

    subgraph PC["Local Windows PC"]
        WFC["wfview Client<br/>Virtual Serial CI-V<br/>(+ opt. rigctld :4533)"]
        BR["RotaRadio Bridge<br/>(Python asyncio)<br/>CI-V Parser + Scope Downsampler"]
        WFC <-->|"com0com CI-V 115200<br/>(Control + Scope 0x27)"| BR
    end

    subgraph Knob["CrowPanel 2.1 ESP32-S3"]
        ESP["ESP-IDF Firmware<br/>LVGL + PCNT + Ring Touch<br/>PSRAM Waterfall Canvas"]
    end

    WFS <-->|"LAN / Internet"| WFC
    BR <-->|"1. USB Serial 921600 (Priority)"| ESP
    BR <-.->|"2. Wi-Fi TCP :7300 (Fallback)"| ESP
```

## 2. Hardware Specifications & Pinout (CrowPanel 2.1" ESP32-S3R8)

- **SoC:** ESP32-S3R8 (Dual-Core LX7 240 MHz, **8 MB Octal PSRAM**, **16 MB Flash**)
- **Display:** 2.1" round IPS 480×480, **ST7701** driver (3-wire SPI init + 16-bit RGB parallel bus)
- **Touch:** **CST826** capacitive touch controller on I2C (`0x15`)
- **I/O Expander:** **PCF8574** on I2C (`0x21`) — LCD power/reset, touch IRQ/reset, and **physical knob push button**

| Peripheral | Signal | ESP32-S3 GPIO / Bus |
| :--- | :--- | :--- |
| **ST7701 (3-wire SPI Init)** | CS / SCK / MOSI | `GPIO 16` / `GPIO 2` / `GPIO 1` |
| **ST7701 (RGB Sync)** | DE / VSYNC / HSYNC / PCLK | `GPIO 40` / `GPIO 7` / `GPIO 15` / `GPIO 41` |
| **ST7701 (16-bit RGB Bus)** | R[0..4] / G[0..5] / B[0..4] | R: `46,3,8,18,17` · G: `14,13,12,11,10,9` · B: `5,45,48,47,21` |
| **Backlight** | PWM Backlight (Active-High) | `GPIO 6` (LEDC PWM) |
| **Onboard Status LED** | Breath / Status LED | `GPIO 43` (LEDC PWM) |
| **I2C Bus (Touch + Expander)** | SDA / SCL | `GPIO 38` / `GPIO 39` |
| **Touch CST826 (`0x15`)** | Reset / IRQ | PCF8574 `P0` / `P2` |
| **LCD Power / Reset** | Power / Reset | PCF8574 `P3` / `P4` |
| **Rotary Encoder** | Phase A / Phase B / **PTT Hold** | `GPIO 42` / `GPIO 4` (**PCNT**) · **PCF8574 `P5`** |

## 3. `wfview` Interface (Icom IC-7300, CI-V Address `0x94`)

| Function | CI-V Command | Notes |
| :--- | :--- | :--- |
| VFO Frequency | `0x03` / `0x05` | 5-byte BCD, 1 Hz resolution |
| Mode & Filter | `0x04` / `0x06` | `LSB`, `USB`, `AM`, `CW`, `RTTY`, `FM` (+ DATA `0x1A 0x06`) |
| VFO A / B | `0x07` (`0x00`/`0x01`) | Active VFO selection |
| PTT (TX/RX) | `0x1C 0x00` (`0x00`/`0x01`) | Dedicated **PTT Hold** with bridge-side safety watchdog |
| S-Meter / TX Power | `0x15 0x02` / `0x15 0x11` | Raw range `0..255` |
| AF / RF / SQL / PWR | `0x14 0x01` / `0x02` / `0x03` / `0x0A` | Raw range `0..255` |
| **Spectrum Scope** | `0x27 0x00` / `0x27 0x11` | 475 bins (`0..160`) per sweep → downsampled to 288 px |

## 4. Bridge ↔ ESP32 Protocol (Dual-Transport: USB + Wi-Fi)

Lightweight binary framing shared identically over **USB Serial (921600 baud)** and **Wi-Fi TCP (`:7300`)**:

```text
[ 0xAA ] [ 0x55 ] [ Type (1B) ] [ Length (2B LE) ] [ Payload (N bytes) ] [ CRC8 (1B) ]
```

- `Type = 0x01`: UTF-8 JSON payload for control commands and transceiver state updates.
- `Type = 0x02`: Binary Spectrum/Waterfall line (`[flags 1B][span_khz 2B][bins 288B]`, ~4.5 KB/s at 15 FPS).

### Transport Priority
1. **USB Serial (Priority):** active whenever USB heartbeat is present (< 5 ms latency).
2. **Wi-Fi TCP (Fallback):** automatically connects to the Windows bridge TCP port if USB heartbeat times out (> 3 s), and seamlessly switches back to USB when reconnected.

## 5. UI & Interaction Design (480×480 Circular LVGL)

- **Hardware Rotary Bezel Ring (`EC28A` / `PCNT`):** cycles between HMI menus/screens (`VFO & SCOPE`, `LEVELS`, `BAND`, `MODE & STEP`, `LINK / STATUS`).
- **Outer Touch Ring (`r = 195..240 px`):** capacitive circular tuning ring using polar angle delta (`atan2`) to adjust the active screen's value (VFO frequency with active step multiplier on `VFO & SCOPE`, `AF`/`RF`/`SQL`/`PWR` level on `LEVELS`, band/mode on their respective screens).
- **Physical Knob Push (`PCF8574 P5`):** exclusively bound to **PTT Hold** regardless of press duration.
- **Central Spectrum + Waterfall:** RGB565 `lv_canvas` in PSRAM (`288×150`) with `wfview`-style color LUT and optional tap-to-tune.
- **Touch Controls:** radial band selector (`160m`–`6m`), mode & step selector, and dedicated circular arc sliders for `AF`, `RF`, `SQL`, and `PWR`.

## 6. Development Roadmap

1. **Phase 1:** Windows Python bridge + live probe against local `wfview` (CI-V Virtual Serial & `rigctld`).
2. **Phase 2:** ESP-IDF hardware bring-up on CrowPanel 2.1" (ST7701 RGB, CST826 touch, PCF8574 PTT Hold, PCNT encoder, outer touch ring).
3. **Phase 3:** Circular LVGL UI + PSRAM Spectrum/Waterfall canvas.
4. **Phase 4:** Dual-transport USB/Wi-Fi integration, tap-to-tune, and tuning ergonomics polish.

## 7. Reference Documentation

- **Hardware (CrowPanel 2.1" ESP32-S3):** [docs/hardware/CROWPANEL_21_REFERENCE.md](hardware/CROWPANEL_21_REFERENCE.md)
- **Graphics (ESP-IDF RGB LCD & LVGL):** [docs/graphics/ESP_IDF_LVGL_GUIDE.md](graphics/ESP_IDF_LVGL_GUIDE.md)
- **`wfview` Integration & External Control:** [docs/wfview/WFVIEW_INTEGRATION.md](wfview/WFVIEW_INTEGRATION.md)
- **Icom IC-7300 CI-V & `0x27` Scope Protocol:** [docs/wfview/IC7300_CIV_PROTOCOL.md](wfview/IC7300_CIV_PROTOCOL.md)
