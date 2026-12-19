# RotaRadioControl — Architettura Tecnica

Controller fisico rotativo + touchscreen circolare basato su **Elecrow CrowPanel 2.1" ESP32-S3 Rotary Display** (480×480 IPS) per pilotare una radio **Icom IC-7300** remota tramite **`wfview` in modalità Client** su Windows.

## 1. Architettura di Sistema

Per ottenere sia il controllo completo dell'IC-7300 (frequenza, modo, VFO, PTT, S-Meter, AF/RF Gain, SQL, RF Power) sia lo **stream Spectrum/Waterfall** (`0x27 0x00`), il canale principale verso `wfview` in modalità Client su Windows è la **Virtual Serial Port (CI-V)** (tramite coppia virtuale `com0com` a 115200 baud). Il bridge supporta anche `rigctld` (`127.0.0.1:4533`) come modalità alternativa *lite* (senza waterfall).

```mermaid
flowchart LR
    subgraph Remote["Stazione Remota"]
        RIG["Icom IC-7300"] <--> WFS["wfview Server"]
    end

    subgraph PC["PC Windows Locale"]
        WFC["wfview Client<br/>Virtual Serial CI-V<br/>(+ opz. rigctld :4533)"]
        BR["RotaRadio Bridge<br/>(Python asyncio)<br/>Parser CI-V + Downsampler Scope"]
        WFC <-->|"com0com CI-V 115200<br/>(Controllo + Scope 0x27)"| BR
    end

    subgraph Knob["CrowPanel 2.1 ESP32-S3"]
        ESP["Firmware ESP-IDF<br/>LVGL + PCNT + Ring Touch<br/>Canvas Waterfall in PSRAM"]
    end

    WFS <-->|"Rete / Internet"| WFC
    BR <-->|"1. USB Serial 921600 (Prioritario)"| ESP
    BR <-.->|"2. Wi-Fi TCP :7300 (Fallback)"| ESP
```

## 2. Specifiche & Pinout Hardware (CrowPanel 2.1" ESP32-S3R8)

- **SoC:** ESP32-S3R8 (Dual-Core LX7 240 MHz, **8 MB Octal PSRAM**, **16 MB Flash**)
- **Display:** 2.1" IPS rotondo 480×480, driver **ST7701** (init 3-wire SPI + bus dati RGB 16-bit)
- **Touch:** Capacitivo **CST826** su I2C (`0x15`)
- **I/O Expander:** **PCF8574** su I2C (`0x21`) — reset/power LCD, interrupt touch e **pulsante fisico della ghiera**

| Periferica | Segnale | GPIO / Bus ESP32-S3 |
| :--- | :--- | :--- |
| **ST7701 (3-wire SPI Init)** | CS / SCK / MOSI | `GPIO 16` / `GPIO 2` / `GPIO 1` |
| **ST7701 (RGB Sync)** | DE / VSYNC / HSYNC / PCLK | `GPIO 40` / `GPIO 7` / `GPIO 15` / `GPIO 41` |
| **ST7701 (RGB 16-bit)** | R[0..4] / G[0..5] / B[0..4] | R: `46,3,8,18,17` · G: `14,13,12,11,10,9` · B: `5,45,48,47,21` |
| **Retroilluminazione** | PWM Backlight (Active-High) | `GPIO 6` (LEDC PWM) |
| **I2C Bus (Touch + Expander)** | SDA / SCL | `GPIO 38` / `GPIO 39` |
| **Touch CST826 (`0x15`)** | Reset / IRQ | PCF8574 `P0` / `P2` |
| **LCD Power / Reset** | Power / Reset | PCF8574 `P3` / `P4` |
| **Rotary Encoder** | Fase A / Fase B / **PTT Hold** | `GPIO 42` / `GPIO 4` (**PCNT**) · **PCF8574 `P5`** |

## 3. Interfacciamento con `wfview` (Icom IC-7300, indirizzo CI-V `0x94`)

| Funzione | Comando CI-V | Note |
| :--- | :--- | :--- |
| Frequenza VFO | `0x03` / `0x05` | BCD 5 byte, risoluzione 1 Hz |
| Modo & Filtro | `0x04` / `0x06` | `LSB`, `USB`, `AM`, `CW`, `RTTY`, `FM` (+ DATA `0x1A 0x06`) |
| VFO A / B | `0x07` (`0x00`/`0x01`) | Selezione VFO attivo |
| PTT (TX/RX) | `0x1C 0x00` (`0x00`/`0x01`) | **PTT Hold** con watchdog di sicurezza lato bridge |
| S-Meter / TX Power | `0x15 0x02` / `0x15 0x11` | Valore `0..255` |
| AF / RF / SQL / PWR | `0x14 0x01` / `0x02` / `0x03` / `0x0A` | Valori `0..255` |
| **Spectrum Scope** | `0x27 0x00` / `0x27 0x11` | 475 punti ampiezza `0..160` → downsampled a 288 px |

## 4. Protocollo Bridge ↔ ESP32 (Dual-Transport: USB + Wi-Fi)

Framing binario leggero identico su **USB Serial (921600 baud)** e **Wi-Fi TCP (`:7300`)**:

```text
[ 0xAA ] [ 0x55 ] [ Type (1B) ] [ Length (2B LE) ] [ Payload (N bytes) ] [ CRC8 (1B) ]
```

- `Type = 0x01`: Payload JSON per comandi e stato radio.
- `Type = 0x02`: Riga binaria Spectrum/Waterfall (`[flags 1B][span_khz 2B][bins 288B]`, ~4.5 KB/s a 15 FPS).

## 5. Piano di Sviluppo

1. **Fase 1:** Bridge Python + test live su `wfview` (CI-V Virtual Serial / `rigctld`).
2. **Fase 2:** Bring-up ESP-IDF su CrowPanel 2.1" (ST7701 RGB, CST826, PCF8574 PTT Hold, PCNT encoder, anello touch).
3. **Fase 3:** UI LVGL circolare 480×480 + Canvas Spectrum/Waterfall in PSRAM.
4. **Fase 4:** Integrazione Dual-Transport USB/Wi-Fi, tap-to-tune e rifinitura.
