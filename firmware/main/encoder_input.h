#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Initialize hardware PCNT quadrature decoder on GPIO 42 / GPIO 4.
 */
esp_err_t encoder_input_init(void);

/**
 * @brief Read and clear accumulated signed detent delta since last call.
 */
int32_t encoder_input_get_delta(void);

/**
 * @brief Poll debounced PTT Hold switch state from PCF8574 P5.
 * @param out_pressed Current debounced state (true = pressed / TX).
 * @param out_changed Set to true when state changed since last call.
 */
esp_err_t encoder_input_poll_ptt(bool *out_pressed, bool *out_changed);

#ifdef __cplusplus
}
#endif
