#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize PCF8574 (0x21) on an existing I2C master bus.
 */
esp_err_t pcf8574_init(i2c_master_bus_handle_t i2c_bus);

/**
 * @brief Execute the mandatory CrowPanel 2.1" LCD & CST826 power-on/reset sequence.
 *
 * Keeps P5 (ENC_SW / PTT Hold) HIGH so the quasi-bidirectional pull-up stays active.
 */
esp_err_t pcf8574_run_boot_sequence(void);

/**
 * @brief Read raw 8-bit PCF8574 input state.
 */
esp_err_t pcf8574_read(uint8_t *out_val);

/**
 * @brief Read debounced logical state of the physical knob push button (PTT Hold, P5).
 * @return true when pressed (active-LOW on hardware).
 */
esp_err_t pcf8574_read_ptt_pressed(bool *out_pressed);

#ifdef __cplusplus
}
#endif
