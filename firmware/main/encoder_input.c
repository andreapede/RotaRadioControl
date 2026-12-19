#include "encoder_input.h"

#include "board_pins.h"
#include "driver/pulse_cnt.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "pcf8574.h"

static const char *TAG = "encoder";

static pcnt_unit_handle_t s_pcnt_unit = NULL;
static int s_last_count = 0;

/* PTT Hold debounce (PCF8574 P5, active-LOW) */
static bool s_ptt_stable = false;
static bool s_ptt_candidate = false;
static int64_t s_ptt_candidate_ts_us = 0;
#define PTT_DEBOUNCE_US 20000 /* 20 ms */

esp_err_t encoder_input_init(void)
{
    pcnt_unit_config_t unit_cfg = {
        .high_limit = 32767,
        .low_limit = -32768,
    };
    ESP_ERROR_CHECK(pcnt_new_unit(&unit_cfg, &s_pcnt_unit));

    /* Hardware glitch filter (~2 us) to suppress contact bounce */
    pcnt_glitch_filter_config_t filter_cfg = {
        .max_glitch_ns = 2000,
    };
    ESP_ERROR_CHECK(pcnt_unit_set_glitch_filter(s_pcnt_unit, &filter_cfg));

    pcnt_chan_config_t chan_a_cfg = {
        .edge_gpio_num = BOARD_ENC_A_GPIO,
        .level_gpio_num = BOARD_ENC_B_GPIO,
    };
    pcnt_channel_handle_t chan_a = NULL;
    ESP_ERROR_CHECK(pcnt_new_channel(s_pcnt_unit, &chan_a_cfg, &chan_a));

    pcnt_chan_config_t chan_b_cfg = {
        .edge_gpio_num = BOARD_ENC_B_GPIO,
        .level_gpio_num = BOARD_ENC_A_GPIO,
    };
    pcnt_channel_handle_t chan_b = NULL;
    ESP_ERROR_CHECK(pcnt_new_channel(s_pcnt_unit, &chan_b_cfg, &chan_b));

    /* Standard quadrature x4 decoding */
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(chan_a,
                                                 PCNT_CHANNEL_EDGE_ACTION_DECREASE,
                                                 PCNT_CHANNEL_EDGE_ACTION_INCREASE));
    ESP_ERROR_CHECK(pcnt_channel_set_level_action(chan_a,
                                                  PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                                  PCNT_CHANNEL_LEVEL_ACTION_INVERSE));
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(chan_b,
                                                 PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                                 PCNT_CHANNEL_EDGE_ACTION_DECREASE));
    ESP_ERROR_CHECK(pcnt_channel_set_level_action(chan_b,
                                                  PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                                  PCNT_CHANNEL_LEVEL_ACTION_INVERSE));

    ESP_ERROR_CHECK(pcnt_unit_enable(s_pcnt_unit));
    ESP_ERROR_CHECK(pcnt_unit_clear_count(s_pcnt_unit));
    ESP_ERROR_CHECK(pcnt_unit_start(s_pcnt_unit));

    s_last_count = 0;
    ESP_LOGI(TAG, "PCNT rotary encoder initialized (A=GPIO%d, B=GPIO%d)",
             BOARD_ENC_A_GPIO, BOARD_ENC_B_GPIO);
    return ESP_OK;
}

int32_t encoder_input_get_delta(void)
{
    if (!s_pcnt_unit) {
        return 0;
    }

    int count = 0;
    if (pcnt_unit_get_count(s_pcnt_unit, &count) != ESP_OK) {
        return 0;
    }

    /* EC28A typically produces 4 quadrature edges per detent (negated to match CW=+1) */
    int diff = count - s_last_count;
    int32_t detents = -(diff / 4);
    if (detents != 0) {
        s_last_count -= detents * 4;
        /* Keep counter well away from 16-bit limits */
        if (s_last_count > 16000 || s_last_count < -16000) {
            pcnt_unit_clear_count(s_pcnt_unit);
            s_last_count = 0;
        }
    }
    return detents;
}

esp_err_t encoder_input_poll_ptt(bool *out_pressed, bool *out_changed)
{
    bool raw = false;
    esp_err_t err = pcf8574_read_ptt_pressed(&raw);
    if (err != ESP_OK) {
        return err;
    }

    int64_t now = esp_timer_get_time();
    if (raw != s_ptt_candidate) {
        s_ptt_candidate = raw;
        s_ptt_candidate_ts_us = now;
    }

    bool changed = false;
    if (s_ptt_candidate != s_ptt_stable && (now - s_ptt_candidate_ts_us) >= PTT_DEBOUNCE_US) {
        s_ptt_stable = s_ptt_candidate;
        changed = true;
    }

    if (out_pressed) {
        *out_pressed = s_ptt_stable;
    }
    if (out_changed) {
        *out_changed = changed;
    }
    return ESP_OK;
}
