# CrowPanel 2.1" ESP32-S3 Rotary Display — Hardware Reference

Consolidated hardware reference for the **Elecrow CrowPanel 2.1-inch HMI ESP32-S3 Rotary Display (480×480 IPS Round Touch Knob Screen)** used as the physical HMI controller in RotaRadioControl.

## 1. Official Vendor Resources & Datasheets

All official schematics, component datasheets, 3D mechanical models, and reference firmware examples are published by Elecrow:

- **GitHub Repository:** [Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen)
- **Official Wiki:** [CrowPanel 2.1inch HMI ESP32 Rotary Display Wiki](https://www.elecrow.com/wiki/index.php?title=CrowPanel_2.1inch-HMI_ESP32_Rotary_Display_480_IPS_Round_Touch_Knob_Screen)

| Document | File in Official Elecrow Repository | Purpose |
| :--- | :--- | :--- |
| **Main Board Schematic (V1.0)** | [`Eagle_SCH&PCB/ESP32_Display_2.1(K)_Main_V1.0.pdf`](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen/blob/main/Eagle_SCH%26PCB/ESP32_Display_2.1(K)_Main_V1.0.pdf) | Full pinout, I2C pull-ups, PCF8574 wiring, power rail & backlight circuit |
| **2.1" Circular IPS Panel Datasheet** | [`Datasheet/2.1Inches Circular_P021B002-IPS(3.3V).pdf`](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen/blob/main/Datasheet/2.1Inches%20Circular_P021B002-IPS(3.3V).pdf) | Panel electrical specs, RGB timing, ST7701S driver interface |
| **CST826 Touch Controller Datasheet** | [`Datasheet/CST826 CST836U_V1.02.pdf`](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen/blob/main/Datasheet/CST826%20CST836U_V1.02.pdf) | I2C register map (`0x15`), touch point format, reset/IRQ timing |
| **EC28A Rotary Encoder Datasheet** | [`Datasheet/EC28A C15H15P3-.pdf`](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen/blob/main/Datasheet/EC28A%20C15H15P3-.pdf) | Mechanical specs, quadrature pulses/detents per revolution, switch ratings |
| **3D Enclosure Model (STEP)** | [`3D file/00-irad-21.stp`](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen/blob/main/3D%20file/00-irad-21.stp) | Mechanical reference for angled desk stands / mounting brackets |
| **Reference Init Code (Arduino / ESPHome)** | [`example/Arduino/RotaryScreen_2_1/RotaryScreen_2_1.ino`](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen/blob/main/example/Arduino/RotaryScreen_2_1/RotaryScreen_2_1.ino) · [`rotary-screen-21-display.yaml`](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen/blob/main/example/esphome/Lesson02/rotary-screen-21-display.yaml) | Verified ST7701 3-wire SPI init sequence, RGB porch timings, and PCF8574 boot flow |

## 2. Core Hardware Specifications

| Subsystem | Specification |
| :--- | :--- |
| **SoC** | Espressif **ESP32-S3R8** (Xtensa dual-core LX7 @ 240 MHz, 512 KB internal SRAM) |
| **Memory** | **8 MB Octal PSRAM** (OPI, 80 MHz) + **16 MB Quad/DIO Flash** |
| **Display** | 2.1" circular IPS, **480 × 480 px**, **ST7701 / ST7701S** driver (3-wire 9-bit SPI init + 16-bit parallel RGB565) |
| **Touch** | **CST826** capacitive touch controller on I2C address **`0x15`** |
| **I/O Expander** | **PCF8574** 8-bit I2C expander on address **`0x21`** |
| **Rotary Knob** | **EC28A** hollow-shaft mechanical quadrature encoder around the display + integrated push switch |
| **Wireless** | 2.4 GHz Wi-Fi (802.11 b/g/n) + Bluetooth 5.0 LE |
| **Expansion / Debug** | USB-C (power + serial/flashing), 12-pin FPC port, UART & I2C 4-pin connectors (`ZX-MX 1.25-4P`), RESET/BOOT buttons |

## 3. Complete GPIO & Bus Pinout

| Peripheral | Signal | ESP32-S3 GPIO / Expander | Notes |
| :--- | :--- | :--- | :--- |
| **ST7701 (3-wire SPI Init)** | `CS` / `SCK` / `MOSI` | `GPIO 16` / `GPIO 2` / `GPIO 1` | 9-bit SPI (no DC line, no MISO), Mode 3 |
| **ST7701 (RGB Sync)** | `DE` / `VSYNC` / `HSYNC` / `PCLK` | `GPIO 40` / `GPIO 7` / `GPIO 15` / `GPIO 41` | Continuous GDMA scanout via `LCD_CAM` |
| **ST7701 (RGB Red 5-bit)** | `R0 .. R4` | `GPIO 46, 3, 8, 18, 17` | Check RGB/BGR order in Section 5 |
| **ST7701 (RGB Green 6-bit)** | `G0 .. G5` | `GPIO 14, 13, 12, 11, 10, 9` | 6-bit green channel |
| **ST7701 (RGB Blue 5-bit)** | `B0 .. B4` | `GPIO 5, 45, 48, 47, 21` | `GPIO 45` is a strapping pin (VDD_SPI) |
| **LCD Backlight** | `BL_PWM` | `GPIO 6` | Active-High LEDC PWM (5–20 kHz) |
| **Onboard Status LED** | `BREATH_LED` | `GPIO 43` | PWM-capable indicator (usable for ON AIR / Link) |
| **Shared I2C Bus** | `SDA` / `SCL` | `GPIO 38` / `GPIO 39` | Shared by CST826 (`0x15`) and PCF8574 (`0x21`) |
| **CST826 Touch (`0x15`)** | `TP_RST` / `TP_INT` | PCF8574 `P0` / `P2` | Reset output / Interrupt line |
| **LCD Power & Reset** | `LCD_PWR` / `LCD_RST` | PCF8574 `P3` / `P4` | Must be sequenced before SPI init |
| **Rotary Encoder** | `Phase A` / `Phase B` | `GPIO 42` / `GPIO 4` | Decoded via ESP32-S3 hardware **PCNT** |
| **Knob Push Button (PTT Hold)** | `ENC_SW` | PCF8574 `P5` | `INPUT_PULLUP`, **Active-LOW** when pressed |

## 4. Mandatory PCF8574 (`0x21`) Power-On & Reset Sequence

Because LCD power, LCD reset, and touch reset are wired through the **PCF8574** expander rather than direct ESP32-S3 GPIOs, firmware bring-up **must** initialize I2C and execute this sequence before sending ST7701 SPI commands or probing CST826:

1. Initialize I2C master on `SDA = GPIO 38`, `SCL = GPIO 39` (100–400 kHz).
2. Configure PCF8574 directions: `P0` (TP_RST), `P2` (TP_INT), `P3` (LCD_PWR), `P4` (LCD_RST) as outputs; `P5` (ENC_SW / PTT) as input (`HIGH` write on PCF8574 enables quasi-bidirectional pull-up).
3. Enable LCD power: `P3 = HIGH`, wait `100 ms`.
4. Pulse LCD reset (`P4`): `HIGH (100 ms)` → `LOW (120 ms)` → `HIGH (120 ms)`.
5. Pulse Touch reset (`P0`): `HIGH (100 ms)` → `LOW (120 ms)` → `HIGH (120 ms)`.
6. Hold `P2 = HIGH` (`120 ms`) during CST826 startup so the touch controller latches I2C address `0x15`.
7. Initialize ST7701 over 3-wire SPI, then start the `esp_lcd_panel_rgb` peripheral, then probe CST826 on `0x15`.

> [!NOTE]
> Remember that the PCF8574 uses quasi-bidirectional I/O: every byte written to the expander must keep bit 5 (`P5`) set to `1` so the internal weak pull-up for the **PTT Hold** switch remains active.

## 5. ST7701S Display Timing & Color-Order Quirk

### Verified RGB Timing Parameters (`P021B002-IPS`, 480×480)

| Parameter | Elecrow Arduino Verified | ESPHome Reference | Notes |
| :--- | :--- | :--- | :--- |
| **Pixel Clock (`PCLK`)** | `12 MHz` | `18 MHz` | Start at `12–16 MHz` for stable PSRAM + Wi-Fi coexistence |
| **HSYNC Polarity / Active** | Polarity `1` | — | Check active edge against flicker |
| **HSYNC FP / PW / BP** | `10` / `4` / `20` | `20` / `10` / `10` | Elecrow factory values (`10/4/20`) are known stable with bounce buffers |
| **VSYNC FP / PW / BP** | `10` / `4` / `20` | `8` / `10` / `10` | Elecrow factory values (`10/4/20`) |
| **PCLK Active Neg** | `0` (rising) | `1` (falling) | Verify pixel sharpness / color alignment on hardware |
| **Bounce Buffer** | `480 × 20 px` | — | Allocates two 20-line internal SRAM DMA buffers (`38.4 KB` total) |

### Red / Blue Channel Order Quirk on ESP-IDF 5

Elecrow's reference firmware notes that under ESP-IDF 5's RGB driver, the 5-bit Red and Blue channels can appear swapped relative to native LVGL `RGB565` pixels:

- **Hardware fix (zero CPU overhead, recommended):** Either order `esp_lcd_rgb_panel_config_t.data_gpio_nums[0..15]` to match ESP-IDF's LSB-to-MSB RGB565 convention (`[B0..B4, G0..G5, R0..R4]` vs `[R0..R4, G0..G5, B0..B4]`) **or** set ST7701 `MADCTL` (`0x36`) to `0x08` (BGR bit) during 3-wire SPI initialization.
- Avoid swapping R/B in software inside `lv_display_flush_cb()` on every pixel.

## 6. CST826 Touch Controller Quirks (`0x15`)

- **Do NOT use `espressif/esp_lcd_touch_cst816s` with chip-ID probing:** The CST826 returns Chip ID `0xA7`, which fails strict CST816S ID validation. Use **`viewesmart/esp_lcd_touch_cst826`** or a lightweight custom I2C driver based on `CST826 CST836U_V1.02.pdf`.
- **Coordinate calibration & jitter:** Elecrow's factory code applies a vertical offset (`y = constrain(raw_y - 20, 0, 479)`) and a `4 px` deadband filter while the finger is held still. Verify whether the offset is required on the target unit during Phase 2 bring-up, especially for accurate center-point calculation (`cx = 240, cy = 240`) of the outer capacitive tuning ring (`r = 195..240 px`).

## 7. ESP32-S3 Peripherals Relevant to Firmware

- **PCNT (Hardware Pulse Counter) for Rotary Encoder:** [ESP-IDF PCNT API Reference](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/pcnt.html) — Use a single PCNT unit with two channels on `GPIO 42` and `GPIO 4` in x4 or x2 quadrature mode + hardware glitch filter (`~1–2 µs`) so fast spins never drop detents even during heavy LVGL redraws.
- **Octal PSRAM & Cache:** [ESP-IDF External RAM Guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/external-ram.html) — Enable Octal PSRAM at 80 MHz, XIP from PSRAM (`CONFIG_SPIRAM_FETCH_INSTRUCTIONS`, `CONFIG_SPIRAM_RODATA`), and 64-byte data cache lines (`CONFIG_ESP32S3_DATA_CACHE_LINE_64B=y`) required by RGB bounce buffers.
- **USB Serial/JTAG:** [ESP-IDF USB Serial/JTAG Console](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/usb-serial-jtag-console.html) — Provides high-speed CDC-ACM serial over USB-C for the primary `921600` baud framed link to the Windows bridge (separate debug logging from the binary protocol stream or disable console output on the protocol port).
