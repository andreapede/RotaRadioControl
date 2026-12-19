#include <stdio.h>
#include "board_pins.h"
#include "display_bringup.h"
#include "driver/i2c_master.h"
#include "encoder_input.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_psram.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "pcf8574.h"

static const char *TAG = "main";

/* Demo VFO state for Phase 2 hardware bring-up */
static int64_t s_vfo_hz = 14074000; /* 20m FT8 default */
static const int32_t s_steps_hz[] = {10, 100, 1000, 10000};
static const char *s_step_labels[] = {"10 Hz", "100 Hz", "1 kHz", "10 kHz"};
static int s_step_idx = 2; /* 1 kHz default */
static bool s_ptt_active = false;
static int32_t s_pcnt_total = 0;
static int32_t s_ring_total = 0;

/* LVGL widgets */
static lv_obj_t *s_bezel_arc = NULL;
static lv_obj_t *s_freq_label = NULL;
static lv_obj_t *s_status_label = NULL;
static lv_obj_t *s_diag_label = NULL;
static lv_obj_t *s_step_label = NULL;

static void format_freq_mhz(int64_t hz, char *buf, size_t len)
{
    int64_t mhz = hz / 1000000;
    int64_t khz = (hz % 1000000) / 1000;
    int64_t rem = hz % 1000;
    snprintf(buf, len, "%lld.%03lld.%03lld", (long long)mhz, (long long)khz, (long long)rem);
}

static void step_btn_cb(lv_event_t *e)
{
    (void)e;
    s_step_idx = (s_step_idx + 1) % (int)(sizeof(s_steps_hz) / sizeof(s_steps_hz[0]));
    if (s_step_label) {
        lv_label_set_text_fmt(s_step_label, "STEP: %s", s_step_labels[s_step_idx]);
    }
    ESP_LOGI(TAG, "Step changed to %s", s_step_labels[s_step_idx]);
}

static void build_bringup_ui(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0B0F19), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);

    /* Outer bezel status ring (r = 228..240) — Red on PTT Hold, Cyan on RX */
    s_bezel_arc = lv_arc_create(scr);
    lv_obj_set_size(s_bezel_arc, 476, 476);
    lv_obj_center(s_bezel_arc);
    lv_arc_set_bg_angles(s_bezel_arc, 0, 360);
    lv_arc_set_angles(s_bezel_arc, 0, 360);
    lv_arc_set_value(s_bezel_arc, 100);
    lv_obj_remove_flag(s_bezel_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_style(s_bezel_arc, NULL, LV_PART_KNOB);
    lv_obj_set_style_arc_width(s_bezel_arc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(s_bezel_arc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x0EA5E9), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x1E293B), LV_PART_MAIN);

    /* Inner guide circle showing the outer touch ring boundary (r = 195 px) */
    lv_obj_t *ring_guide = lv_obj_create(scr);
    lv_obj_set_size(ring_guide, BOARD_TOUCH_RING_MIN_R * 2, BOARD_TOUCH_RING_MIN_R * 2);
    lv_obj_center(ring_guide);
    lv_obj_set_style_radius(ring_guide, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ring_guide, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ring_guide, 1, 0);
    lv_obj_set_style_border_color(ring_guide, lv_color_hex(0x334155), 0);
    lv_obj_remove_flag(ring_guide, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    /* Title / Header */
    lv_obj_t *title = lv_label_create(scr);
    lv_label_set_text(title, "ROTARADIOCONTROL  •  BRING-UP");
    lv_obj_set_style_text_color(title, lv_color_hex(0x64748B), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_14, 0);
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -110);

    /* RX / ON AIR badge */
    s_status_label = lv_label_create(scr);
    lv_label_set_text(s_status_label, "RX  STANDBY");
    lv_obj_set_style_text_color(s_status_label, lv_color_hex(0x38BDF8), 0);
    lv_obj_set_style_text_font(s_status_label, &lv_font_montserrat_20, 0);
    lv_obj_align(s_status_label, LV_ALIGN_CENTER, 0, -72);

    /* Main VFO Frequency Readout */
    s_freq_label = lv_label_create(scr);
    char fbuf[24];
    format_freq_mhz(s_vfo_hz, fbuf, sizeof(fbuf));
    lv_label_set_text(s_freq_label, fbuf);
    lv_obj_set_style_text_color(s_freq_label, lv_color_hex(0xF8FAFC), 0);
    lv_obj_set_style_text_font(s_freq_label, &lv_font_montserrat_36, 0);
    lv_obj_align(s_freq_label, LV_ALIGN_CENTER, 0, -18);

    lv_obj_t *mhz_lbl = lv_label_create(scr);
    lv_label_set_text(mhz_lbl, "MHz  (IC-7300 DEMO)");
    lv_obj_set_style_text_color(mhz_lbl, lv_color_hex(0x94A3B8), 0);
    lv_obj_set_style_text_font(mhz_lbl, &lv_font_montserrat_14, 0);
    lv_obj_align(mhz_lbl, LV_ALIGN_CENTER, 0, 22);

    /* Interactive Step Pill */
    lv_obj_t *step_btn = lv_button_create(scr);
    lv_obj_set_size(step_btn, 160, 42);
    lv_obj_align(step_btn, LV_ALIGN_CENTER, 0, 68);
    lv_obj_set_style_radius(step_btn, 21, 0);
    lv_obj_set_style_bg_color(step_btn, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_border_width(step_btn, 1, 0);
    lv_obj_set_style_border_color(step_btn, lv_color_hex(0x0EA5E9), 0);
    lv_obj_add_event_cb(step_btn, step_btn_cb, LV_EVENT_CLICKED, NULL);

    s_step_label = lv_label_create(step_btn);
    lv_label_set_text_fmt(s_step_label, "STEP: %s", s_step_labels[s_step_idx]);
    lv_obj_set_style_text_font(s_step_label, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(s_step_label, lv_color_hex(0xE2E8F0), 0);
    lv_obj_center(s_step_label);

    /* Hardware diagnostic line */
    s_diag_label = lv_label_create(scr);
    lv_label_set_text(s_diag_label, "PCNT: 0 | RING: 0 | TP: ---");
    lv_obj_set_style_text_color(s_diag_label, lv_color_hex(0x94A3B8), 0);
    lv_obj_set_style_text_font(s_diag_label, &lv_font_montserrat_14, 0);
    lv_obj_align(s_diag_label, LV_ALIGN_CENTER, 0, 122);
}

static void ui_update_loop(void)
{
    char fbuf[24];
    int64_t last_shown_hz = -1;
    bool last_shown_ptt = false;
    uint32_t tick = 0;

    while (1) {
        /* 1. Read physical rotary encoder (PCNT) */
        int32_t pcnt_d = encoder_input_get_delta();
        if (pcnt_d != 0) {
            s_pcnt_total += pcnt_d;
            s_vfo_hz += (int64_t)pcnt_d * s_steps_hz[s_step_idx];
            if (s_vfo_hz < 30000) s_vfo_hz = 30000;
            if (s_vfo_hz > 74800000) s_vfo_hz = 74800000;
        }

        /* 2. Read outer capacitive touch ring */
        int32_t ring_d = display_consume_ring_delta();
        if (ring_d != 0) {
            s_ring_total += ring_d;
            s_vfo_hz += (int64_t)ring_d * s_steps_hz[s_step_idx];
            if (s_vfo_hz < 30000) s_vfo_hz = 30000;
            if (s_vfo_hz > 74800000) s_vfo_hz = 74800000;
        }

        /* 3. Poll debounced PTT Hold button (PCF8574 P5) */
        bool ptt_changed = false;
        if (encoder_input_poll_ptt(&s_ptt_active, &ptt_changed) == ESP_OK && ptt_changed) {
            ESP_LOGI(TAG, "PTT Hold -> %s", s_ptt_active ? "TX (ON AIR)" : "RX");
            display_set_status_led(s_ptt_active ? 100 : 15);
        }

        /* 4. Update LVGL UI safely under lock */
        if (lvgl_port_lock(10)) {
            if (s_vfo_hz != last_shown_hz) {
                last_shown_hz = s_vfo_hz;
                format_freq_mhz(s_vfo_hz, fbuf, sizeof(fbuf));
                lv_label_set_text(s_freq_label, fbuf);
            }

            if (s_ptt_active != last_shown_ptt) {
                last_shown_ptt = s_ptt_active;
                if (s_ptt_active) {
                    lv_label_set_text(s_status_label, "ON AIR  (PTT HOLD)");
                    lv_obj_set_style_text_color(s_status_label, lv_color_hex(0xEF4444), 0);
                    lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0xEF4444), LV_PART_INDICATOR);
                } else {
                    lv_label_set_text(s_status_label, "RX  STANDBY");
                    lv_obj_set_style_text_color(s_status_label, lv_color_hex(0x38BDF8), 0);
                    lv_obj_set_style_arc_color(s_bezel_arc, lv_color_hex(0x0EA5E9), LV_PART_INDICATOR);
                }
            }

            if ((tick % 5) == 0) {
                touch_diag_t td = {0};
                display_get_touch_diag(&td);
                if (td.pressed) {
                    lv_label_set_text_fmt(s_diag_label,
                                          "PCNT:%ld  RING:%ld\nTP:(%ld,%ld) r=%ld%s",
                                          (long)s_pcnt_total,
                                          (long)s_ring_total,
                                          (long)td.last_x,
                                          (long)td.last_y,
                                          (long)td.last_r,
                                          td.in_ring ? " [RING]" : "");
                } else {
                    lv_label_set_text_fmt(s_diag_label,
                                          "PCNT:%ld  RING:%ld  PTT:%s",
                                          (long)s_pcnt_total,
                                          (long)s_ring_total,
                                          s_ptt_active ? "TX" : "RX");
                }
            }
            lvgl_port_unlock();
        }

        tick++;
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== RotaRadioControl Phase 2 Bring-Up (CrowPanel 2.1\" ESP32-S3) ===");
    ESP_LOGI(TAG, "PSRAM size: %u bytes", (unsigned)esp_psram_get_size());

    /* 1. Initialize shared I2C bus (CST826 @ 0x15, PCF8574 @ 0x21) */
    i2c_master_bus_config_t i2c_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = BOARD_I2C_PORT,
        .sda_io_num = BOARD_I2C_SDA_GPIO,
        .scl_io_num = BOARD_I2C_SCL_GPIO,
        .glitch_ignore_cnt = 7,
        .flags = {
            .enable_internal_pullup = true,
        },
    };
    i2c_master_bus_handle_t i2c_bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&i2c_cfg, &i2c_bus));

    /* 2. Mandatory PCF8574 power-on & reset sequence before LCD/Touch init */
    ESP_ERROR_CHECK(pcf8574_init(i2c_bus));
    ESP_ERROR_CHECK(pcf8574_run_boot_sequence());

    /* 3. Initialize hardware PCNT rotary encoder */
    ESP_ERROR_CHECK(encoder_input_init());

    /* 4. Initialize ST7701 RGB display, CST826 touch, and LVGL */
    ESP_ERROR_CHECK(display_bringup_init(i2c_bus, NULL, NULL));

    /* 5. Build bring-up screen */
    if (lvgl_port_lock(0)) {
        build_bringup_ui();
        lvgl_port_unlock();
    }

    /* 6. Enter input/UI polling loop */
    ui_update_loop();
}
