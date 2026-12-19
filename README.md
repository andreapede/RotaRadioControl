# RotaRadioControl

Controller fisico rotativo + touchscreen circolare con **Spectrum & Waterfall in tempo reale** basato su **Elecrow CrowPanel 2.1" ESP32-S3 Rotary Display** (480×480 IPS) per pilotare una radio **Icom IC-7300** remota tramite **`wfview` in modalità Client** su Windows.

## Caratteristiche principali

- **Doppia sintonia VFO** con moltiplicatore selezionabile (`10 Hz`, `100 Hz`, `1 kHz`, `10 kHz`):
  - Ghiera meccanica con lettura hardware `PCNT` (zero scatti persi).
  - Anello touch circolare sul bordo esterno del display (`r = 195..240 px`).
- **PTT Hold dedicato**: la pressione fisica della ghiera (`PCF8574 P5`) attiva esclusivamente la trasmissione finché resta premuta, con anello rosso ON AIR, Power Meter e watchdog di sicurezza lato bridge.
- **Spectrum + Waterfall centrale**: stream CI-V `0x27 0x00` da `wfview` (Virtual Serial Port via `com0com`), downsampled dal bridge e renderizzato su `lv_canvas` RGB565 in PSRAM (con supporto *tap-to-tune*).
- **Controllo completo IC-7300**: VFO A/B, cambio banda radiale (`160m`–`6m`), modi (`LSB/USB/CW/AM/FM/RTTY/DATA`), livelli `AF`, `RF`, `SQL`, `PWR` e S-Meter / TX Power ad arco.
- **Dual-Transport**: collegamento **USB Serial prioritario** (latenza minima, dati + alimentazione su singolo cavo) con **fallback automatico Wi-Fi TCP**.

## Struttura del repository

```text
RotaRadioControl/
├── bridge/         # Servizio Windows Python asyncio (wfview CI-V / rigctld <-> ESP32)
├── firmware/       # Firmware ESP-IDF nativo + LVGL per CrowPanel 2.1" ESP32-S3
└── docs/           # Documentazione tecnica e architettura
```

Vedi [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) per il pinout completo, il protocollo di framing binario e il piano di sviluppo.
