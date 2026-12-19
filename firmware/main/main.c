#include "board_pins.h"
#include "display_bringup.h"
#include "driver/i2c_master.h"
#include "encoder_input.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_psram.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pcf8574.h"
#include "ui_hmi.h"

static const char *TAG = "main";

static void hmi_loop(void)
{
    int32_t pcnt_total = 0;
    int32_t ring_total = 0;
    bool ptt_active = false;
    uint32_t tick = 0;

    while (1) {
        /* 1. Hardware rotary bezel encoder (PCNT) -> switches between HMI menus */
        int32_t pcnt_d = encoder_input_get_delta();
        if (pcnt_d != 0) {
            pcnt_total += pcnt_d;
        }

        /* 2. Outer capacitive touch ring -> adjusts active screen's value */
        int32_t ring_d = display_consume_ring_delta();
        if (ring_d != 0) {
            ring_total += ring_d;
        }

        /* 3. Debounced PTT Hold switch (PCF8574 P5, active-LOW) */
        bool ptt_changed = false;
        if (encoder_input_poll_ptt(&ptt_active, &ptt_changed) == ESP_OK && ptt_changed) {
            ESP_LOGI(TAG, "PTT Hold -> %s", ptt_active ? "TX (ON AIR)" : "RX");
            display_set_status_led(ptt_active ? 100 : 15);
        }

        /* 4. Update LVGL UI safely under lock */
        if (lvgl_port_lock(10)) {
            if (pcnt_d != 0) {
                ui_hmi_ring_step(pcnt_d);
            }
            if (ring_d != 0) {
                ui_hmi_encoder_step(ring_d);
            }
            if (ptt_changed) {
                ui_hmi_set_ptt(ptt_active);
            }

            touch_diag_t td = {0};
            display_get_touch_diag(&td);
            ui_hmi_tick(tick, pcnt_total, ring_total, &td);

            lvgl_port_unlock();
        }

        tick++;
        vTaskDelay(pdMS_TO_TICKS(15));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== RotaRadioControl Phase 3 HMI (CrowPanel 2.1\" ESP32-S3) ===");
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

    /* 5. Build 5-screen circular HMI */
    if (lvgl_port_lock(0)) {
        ui_hmi_init();
        lvgl_port_unlock();
    }

    /* 6. Enter HMI event/render loop */
    hmi_loop();
}
