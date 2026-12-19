# RotaRadioControl — CrowPanel 2.1" Firmware (Phase 2 Bring-Up)

Native **ESP-IDF + LVGL** firmware for the **Elecrow CrowPanel 2.1" ESP32-S3 Rotary Display** (`480×480` round IPS, `ST7701`, `CST826`, `PCF8574`, `8 MB Octal PSRAM`, `16 MB Flash`).

## What Phase 2 Verifies

- Shared I2C bus (`GPIO 38 / 39`) & mandatory `PCF8574 (0x21)` LCD/Touch boot sequence
- `ST7701` 3-wire SPI init + 16-bit RGB565 panel (`2×` PSRAM framebuffers + 20-line SRAM bounce buffers)
- Backlight PWM (`GPIO 6`) & status LED (`GPIO 43`)
- `CST826 (0x15)` capacitive touch + outer tuning ring (`r = 195..240 px`, polar `atan2f`)
- Hardware `PCNT` quadrature rotary encoder (`GPIO 42 / 4`)
- Dedicated **PTT Hold** knob switch (`PCF8574 P5`, active-LOW) with red **ON AIR** bezel indicator

## Build & Flash (Windows, `COM3`)

Activate ESP-IDF (installed via `eim` in `C:\Espressif`), then:

```powershell
cd H:\ORCA\rotaradiocontrol\firmware
idf.py set-target esp32s3
idf.py build
idf.py -p COM3 flash monitor
```

Press `Ctrl+]` to exit the serial monitor.
