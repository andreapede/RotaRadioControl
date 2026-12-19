#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t last_x;
    int32_t last_y;
    int32_t last_r;
    bool pressed;
    bool in_ring;
} touch_diag_t;

/**
 * @brief Initialize backlight PWM, onboard status LED, ST7701 RGB LCD, CST826 touch, and LVGL.
 *
 * Caller MUST initialize I2C and run pcf8574_run_boot_sequence() before calling this.
 */
esp_err_t display_bringup_init(i2c_master_bus_handle_t i2c_bus,
                               lv_display_t **out_disp,
                               lv_indev_t **out_indev);

/**
 * @brief Set LCD backlight brightness (0..100%).
 */
esp_err_t display_set_backlight(uint8_t percent);

/**
 * @brief Set onboard status LED brightness (0..100%).
 */
esp_err_t display_set_status_led(uint8_t percent);

/**
 * @brief Consume accumulated tuning detents from the outer capacitive touch ring.
 */
int32_t display_consume_ring_delta(void);

/**
 * @brief Snapshot latest touch diagnostics for Phase 2 bring-up UI.
 */
void display_get_touch_diag(touch_diag_t *out_diag);

#ifdef __cplusplus
}
#endif
