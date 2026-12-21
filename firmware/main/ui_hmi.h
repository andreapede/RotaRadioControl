#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "display_bringup.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_PAGE_VFO = 0,
    UI_PAGE_LEVELS,
    UI_PAGE_BAND,
    UI_PAGE_MODE_STEP,
    UI_PAGE_COND,
    UI_PAGE_LINK,
    UI_PAGE_COUNT
} ui_page_t;

/**
 * @brief Build all 6 circular HMI pages + global bezel & page indicator.
 *
 * Must be called while holding the LVGL port lock.
 */
void ui_hmi_init(void);

/**
 * @brief Advance/retreat active menu page from the outer capacitive touch ring.
 *
 * Must be called while holding the LVGL port lock.
 */
void ui_hmi_ring_step(int32_t delta);

/**
 * @brief Route physical PCNT rotary encoder delta to the active screen's value.
 *
 * Must be called while holding the LVGL port lock.
 */
void ui_hmi_encoder_step(int32_t delta);

/**
 * @brief Update dedicated PTT Hold state (red ON AIR bezel + badge).
 *
 * Must be called while holding the LVGL port lock.
 */
void ui_hmi_set_ptt(bool active);

/**
 * @brief Periodic UI refresh (demo waterfall sweep, S-meter, diagnostics).
 *
 * Must be called while holding the LVGL port lock.
 */
void ui_hmi_tick(uint32_t tick_idx,
                 int32_t pcnt_total,
                 int32_t ring_total,
                 const touch_diag_t *diag);

#ifdef __cplusplus
}
#endif