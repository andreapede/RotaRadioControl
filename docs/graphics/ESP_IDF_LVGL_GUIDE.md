# ESP-IDF & LVGL Graphics Development Guide (480×480 Circular RGB HMI)

Key graphics stack documentation, driver architecture, anti-tearing configuration, and LVGL design patterns tailored for the **Elecrow CrowPanel 2.1" ESP32-S3** (`ST7701` RGB + `8 MB Octal PSRAM` + `CST826` touch).

## 1. Official Documentation & Espressif Components

### ESP-IDF & Espressif Component Registry
- **ESP-IDF LCD Driver Overview (`esp_lcd`):** [docs.espressif.com/.../peripherals/lcd/index.html](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/lcd/index.html)
- **ESP-IDF RGB LCD Panel Driver (`esp_lcd_panel_rgb`):** [docs.espressif.com/.../peripherals/lcd/rgb_lcd.html](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/lcd/rgb_lcd.html)
- **ESP-IDF External RAM (PSRAM) Configuration:** [docs.espressif.com/.../api-guides/external-ram.html](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-guides/external-ram.html)
- **Managed Components (`idf_component.yml`):**
  - `espressif/esp_lcd_st7701` — 3-wire SPI + parallel RGB panel driver for ST7701(S)
  - `espressif/esp_lvgl_port` (or `espressif/esp_lvgl_adapter`) — LVGL tick timer, mutex locking, RGB anti-tearing, and touch binding
  - `espressif/esp_lcd_touch` — Core touch abstraction layer
  - `viewesmart/esp_lcd_touch_cst826` — CST826 I2C touch driver (avoids CST816S Chip-ID `0xA7` mismatch)

### LVGL Official Documentation
- **LVGL Core Docs:** [docs.lvgl.io/master/](https://docs.lvgl.io/master/)
- **Display Interface & Render Modes:** [docs.lvgl.io/master/details/main-modules/display/](https://docs.lvgl.io/master/details/main-modules/display/index.html)
- **Canvas Widget (`lv_canvas`):** [docs.lvgl.io/master/details/widgets/canvas.html](https://docs.lvgl.io/master/details/widgets/canvas.html)
- **Arc Widget (`lv_arc`):** [docs.lvgl.io/master/details/widgets/arc.html](https://docs.lvgl.io/master/details/widgets/arc.html)
- **Input Devices (`lv_indev`):** [docs.lvgl.io/master/details/main-modules/indev.html](https://docs.lvgl.io/master/details/main-modules/indev.html)

---

## 2. ESP32-S3 RGB LCD Architecture & Anti-Tearing

Unlike SPI displays, an RGB panel has **no internal GRAM**. The ESP32-S3 `LCD_CAM` + GDMA peripheral must continuously stream `480 × 480 × 2 B = 460.8 KB` per frame from PSRAM at the pixel clock rate (`PCLK`).

### Avoiding Screen Tearing & PSRAM Bandwidth Drift

1. **Double Frame Buffer in PSRAM (`num_fbs = 2`, `fb_in_psram = true`):**
   - Two full 480×480 RGB565 frame buffers (`~922 KB` total out of `8 MB` PSRAM) let GDMA scan out the active buffer while LVGL renders into the back buffer, swapping on `VSYNC`/`VBLANK`.
2. **Bounce Buffer Mode (`bounce_buffer_size_px = 480 * 20`):**
   - Allocates two small `20`-line buffers in **internal SRAM** (`480 × 20 × 2 B = 19.2 KB` each). The CPU copies PSRAM slices through the data cache into SRAM while GDMA reads exclusively from internal SRAM.
   - Prevents horizontal *screen drift* and flicker when **Wi-Fi**, **USB**, and **PSRAM waterfall updates** compete for the Octal PSRAM bus.
3. **Mandatory `sdkconfig` Options for ESP32-S3 RGB + Bounce Buffer:**
   ```ini
   CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240=y
   CONFIG_SPIRAM=y
   CONFIG_SPIRAM_MODE_OCT=y
   CONFIG_SPIRAM_SPEED_80M=y
   CONFIG_SPIRAM_FETCH_INSTRUCTIONS=y
   CONFIG_SPIRAM_RODATA=y
   CONFIG_ESP32S3_DATA_CACHE_64KB=y
   CONFIG_ESP32S3_DATA_CACHE_LINE_64B=y
   ```
   > [!IMPORTANT]
   > Espressif explicitly requires `CONFIG_ESP32S3_DATA_CACHE_LINE_64B=y` whenever RGB bounce buffer mode is enabled on ESP32-S3.

---

## 3. LVGL Integration & Thread-Safety Model

LVGL is **strictly single-threaded** — never call `lv_*` APIs from ISRs, PCNT callbacks, I2C polling tasks, or USB/Wi-Fi receive tasks.

- **Dedicated LVGL Task:** Run `lv_timer_handler()` inside a pinned FreeRTOS task (recommended: same core as RGB LCD init, e.g., Core 1) guarded by a recursive mutex (`lvgl_port_lock()` / `lvgl_port_unlock()`).
- **Producer → UI Queues:**
  - `PCNT` encoder task → sends signed step deltas (`int32_t`) via FreeRTOS queue.
  - `PCF8574 P5` task → sends debounced **PTT Hold** press/release state immediately to both the transport TX task (minimum latency) and the UI state model.
  - USB/Wi-Fi RX task → decodes `0x01` JSON state updates and `0x02` binary scope lines into a lock-protected shared state / single-slot latest-scope ring buffer so the UI always renders the freshest waterfall row without backlog lag.
- **Render Mode Selection:**
  - Use **`LV_DISPLAY_RENDER_MODE_DIRECT`** (with `num_fbs = 2` and VSYNC sync via `esp_lvgl_port`) so LVGL only re-renders invalidated dirty rectangles (e.g., frequency digits, S-Meter arc, waterfall canvas) while remaining tear-free.

---

## 4. Real-Time Spectrum & Waterfall Canvas (`lv_canvas` in PSRAM)

The central waterfall/spectrum display renders incoming `Type = 0x02` frames (`288` bins, values `0..255`, up to `15 FPS`).

### Memory Layout & Fast Rendering
- **Canvas Size:** `288 × H` pixels (e.g., `288 × 150`: top `50 px` live spectrum trace + bottom `100 px` scrolling waterfall).
- **Color Format:** `LV_COLOR_FORMAT_RGB565` (2 bytes/pixel → `288 × 150 × 2 B = 86.4 KB`), allocated in PSRAM with `heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)`.
- **Zero-Allocation Update Loop (per incoming scope line):**
  1. **Waterfall scroll:** Shift the waterfall rows down by 1 line using `memmove(&wf[row_stride], &wf[0], (wf_height - 1) * row_stride)` (or maintain a circular row index if using a custom draw callback).
  2. **New waterfall line:** Map each of the `288` incoming `uint8_t` bin amplitudes (`0..255`) through a precomputed **256-entry `uint16_t` RGB565 `wfview`-style color LUT** (deep navy → blue → cyan → yellow → orange → red/white) directly into row `0` of the waterfall slice.
  3. **Spectrum trace:** Clear the top `50 px` spectrum slice to background color, draw the vertical filled bars / polyline for the `288` bins, and overlay the center-tuning reticle line (and passband width shading).
  4. **Targeted Refresh:** Call `lv_obj_invalidate(canvas)` once per received line (`<= 15 Hz`) instead of invalidating the full 480×480 screen.

### Tap-to-Tune Math (Center Mode)
When the user taps `(x, y)` inside the spectrum/waterfall canvas of width `W = 288` centered at `x_center`:
```c
float norm = ((float)(tap_x - canvas_x0) / (float)canvas_w) - 0.5f; // -0.5 .. +0.5
int32_t delta_hz = (int32_t)(norm * (float)(span_khz * 1000));
int64_t target_hz = round_to_step(current_vfo_hz + delta_hz, active_step_hz);
```

---

## 5. Circular HMI Layout & Interaction Patterns (480×480 Round)

Because the corners of a 480×480 square buffer are physically clipped by the circular bezel (`radius = 240 px`, center `(240, 240)`), every interactive widget must lie inside the inscribed circle.

### Radial Zone Map
| Radius (`px` from center) | Function | LVGL Implementation |
| :--- | :--- | :--- |
| `r = 228 .. 240` | **ON AIR / Status Bezel Ring** | Full-circle `lv_arc` (red glow on PTT Hold, subtle accent on RX, amber on Wi-Fi fallback) |
| `r = 195 .. 240` | **Outer Capacitive Touch Ring (Value Tuning)** | Custom touch gesture interceptor using polar angle delta (`atan2f`) to adjust the active screen's value |
| `r = 155 .. 195` | **Top Arc S-Meter / TX Power & Bottom Mode/Step Pills** | `lv_arc` (non-clickable indicator) + compact curved/positioned buttons |
| `r = 0 .. 155` | **Frequency Readout + Central Spectrum/Waterfall** | High-contrast tabular monospace font + `288 × H` `lv_canvas` |
| **Dedicated Screens** | **AF / RF / SQL / PWR Arc Sliders, Radial Band Wheel, Mode/Step, Link Info** | Switched via **hardware rotary bezel (`PCNT`)**; values edited by outer touch ring or touch controls |

### Outer Capacitive Touch Ring (`atan2f`) Algorithm
1. On `TOUCH_DOWN`, compute distance from center `r = hypotf(x - 240, y - 240)`.
2. If `r >= 195`, capture the gesture as **Value Tuning** (suppress underlying LVGL clicks) and record `last_angle = atan2f(y - 240, x - 240)`.
3. On each subsequent touch sample while pressed:
   - Compute `delta = cur_angle - last_angle`, wrapping across `±π` (`if (delta > M_PI) delta -= 2*M_PI; if (delta < -M_PI) delta += 2*M_PI;`).
   - Accumulate `angle_accum += delta`.
   - For every fine threshold step (e.g., `8°` per detent), emit a `+1` or `-1` value delta for the active screen. The **hardware rotary bezel (`PCNT`)** cycles between screens/menus.

### `lv_arc` Guidelines
- **S-Meter / TX Power Meter:** Disable clickability (`lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE)`), hide knob (`lv_obj_remove_style(arc, NULL, LV_PART_KNOB)`), and configure start/end angles (e.g., `205°` to `335°` across the top rim).
- **Analog Level Overlays (`AF`, `RF`, `SQL`, `PWR`):** Keep `LV_OBJ_FLAG_CLICKABLE` enabled, map `0..100` directly to bridge JSON level commands, and throttle outgoing updates (`~50 ms`) while dragging so CI-V traffic stays lean.
- **Circular Clipping:** Set `lv_obj_set_style_radius(scr, LV_RADIUS_CIRCLE, 0)` and `lv_obj_set_style_clip_corner(scr, true, 0)` on circular containers when needed, but avoid full-screen rounded-corner clipping on the root screen to save CPU blending cost.
