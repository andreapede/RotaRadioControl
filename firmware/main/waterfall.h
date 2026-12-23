#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WF_WIDTH        288
#define WF_SPEC_HEIGHT  46
#define WF_FALL_HEIGHT  84
#define WF_HEIGHT       (WF_SPEC_HEIGHT + WF_FALL_HEIGHT) /* 130 px */

/**
 * @brief Create a PSRAM-backed Spectrum + Waterfall lv_canvas widget.
 *
 * Must be called while holding the LVGL port lock.
 */
lv_obj_t *waterfall_create(lv_obj_t *parent);

/**
 * @brief Push a new 288-bin spectrum line (values 0..255) and refresh canvas.
 *
 * Must be called while holding the LVGL port lock.
 */
void waterfall_push_line(const uint8_t bins[WF_WIDTH]);

/**
 * @brief Generate a synthetic demo sweep line (until live bridge data arrives).
 *
 * Must be called while holding the LVGL port lock.
 */
void waterfall_push_demo_line(uint32_t frame_idx, int64_t vfo_hz, int32_t span_khz);

#ifdef __cplusplus
}
#endif
