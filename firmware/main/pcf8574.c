#include "pcf8574.h"

#include "board_pins.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "pcf8574";

static i2c_master_dev_handle_t s_dev = NULL;
static SemaphoreHandle_t s_mutex = NULL;
static uint8_t s_shadow = PCF8574_BIT_ENC_SW; /* P5 must always stay 1 (input pull-up) */

static esp_err_t pcf8574_write_locked(uint8_t val)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Always keep P5 (ENC_SW / PTT Hold) high so internal pull-up stays active */
    val |= PCF8574_BIT_ENC_SW;
    esp_err_t err = i2c_master_transmit(s_dev, &val, 1, 50);
    if (err == ESP_OK) {
        s_shadow = val;
    }
    return err;
}

static esp_err_t pcf8574_set_bits(uint8_t set_mask, uint8_t clear_mask)
{
    if (!s_mutex) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    uint8_t next = (uint8_t)((s_shadow | set_mask) & ~clear_mask);
    esp_err_t err = pcf8574_write_locked(next);
    xSemaphoreGive(s_mutex);
    return err;
}

esp_err_t pcf8574_init(i2c_master_bus_handle_t i2c_bus)
{
    if (!i2c_bus) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_mutex) {
        s_mutex = xSemaphoreCreateMutex();
        if (!s_mutex) {
            return ESP_ERR_NO_MEM;
        }
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BOARD_I2C_ADDR_PCF8574,
        .scl_speed_hz = BOARD_I2C_FREQ_HZ,
    };

    esp_err_t err = i2c_master_bus_add_device(i2c_bus, &dev_cfg, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add PCF8574 @ 0x%02X: %s", BOARD_I2C_ADDR_PCF8574, esp_err_to_name(err));
        return err;
    }

    /* Set safe default state with P5 input pull-up enabled */
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    err = pcf8574_write_locked(PCF8574_BIT_ENC_SW | PCF8574_BIT_TP_INT);
    xSemaphoreGive(s_mutex);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "PCF8574 initial write failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "PCF8574 initialized at 0x%02X", BOARD_I2C_ADDR_PCF8574);
    return ESP_OK;
}

esp_err_t pcf8574_run_boot_sequence(void)
{
    if (!s_dev || !s_mutex) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Running mandatory PCF8574 LCD/Touch power-on sequence...");

    /* Step 3: Enable LCD power (P3 = HIGH), wait 100 ms */
    ESP_ERROR_CHECK(pcf8574_set_bits(PCF8574_BIT_LCD_PWR, 0));
    vTaskDelay(pdMS_TO_TICKS(100));

    /* Step 4: Pulse LCD reset (P4): HIGH (100ms) -> LOW (120ms) -> HIGH (120ms) */
    ESP_ERROR_CHECK(pcf8574_set_bits(PCF8574_BIT_LCD_RST, 0));
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_ERROR_CHECK(pcf8574_set_bits(0, PCF8574_BIT_LCD_RST));
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_ERROR_CHECK(pcf8574_set_bits(PCF8574_BIT_LCD_RST, 0));
    vTaskDelay(pdMS_TO_TICKS(120));

    /* Step 5: Pulse Touch reset (P0): HIGH (100ms) -> LOW (120ms) -> HIGH (120ms) */
    ESP_ERROR_CHECK(pcf8574_set_bits(PCF8574_BIT_TP_RST, 0));
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_ERROR_CHECK(pcf8574_set_bits(0, PCF8574_BIT_TP_RST));
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_ERROR_CHECK(pcf8574_set_bits(PCF8574_BIT_TP_RST, 0));
    vTaskDelay(pdMS_TO_TICKS(120));

    /* Step 6: Hold P2 (TP_INT) HIGH during CST826 startup so it latches 0x15 */
    ESP_ERROR_CHECK(pcf8574_set_bits(PCF8574_BIT_TP_INT, 0));
    vTaskDelay(pdMS_TO_TICKS(120));

    ESP_LOGI(TAG, "PCF8574 boot sequence complete (shadow=0x%02X)", s_shadow);
    return ESP_OK;
}

esp_err_t pcf8574_read(uint8_t *out_val)
{
    if (!s_dev || !s_mutex || !out_val) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    esp_err_t err = i2c_master_receive(s_dev, out_val, 1, 50);
    xSemaphoreGive(s_mutex);
    return err;
}

esp_err_t pcf8574_read_ptt_pressed(bool *out_pressed)
{
    if (!out_pressed) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t val = 0xFF;
    esp_err_t err = pcf8574_read(&val);
    if (err != ESP_OK) {
        return err;
    }
    /* Active-LOW on hardware */
    *out_pressed = ((val & PCF8574_BIT_ENC_SW) == 0);
    return ESP_OK;
}
