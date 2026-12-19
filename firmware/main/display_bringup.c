#include "display_bringup.h"

#include <math.h>
#include "board_pins.h"
#include "driver/ledc.h"
#include "esp_lcd_panel_io_additions.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_st7701.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_touch_cst826.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"

static const char *TAG = "display";

#define BL_LEDC_TIMER       LEDC_TIMER_0
#define BL_LEDC_CHANNEL     LEDC_CHANNEL_0
#define LED_LEDC_CHANNEL    LEDC_CHANNEL_1
#define LEDC_MAX_DUTY       1023

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Outer touch ring state (polar atan2 angle delta) */
static int32_t s_ring_delta_accum = 0;
static bool s_ring_active = false;
static float s_ring_last_angle = 0.0f;
static float s_ring_angle_accum = 0.0f;
static const float RING_DETENT_RAD = (8.0f * (float)M_PI / 180.0f); /* 8 deg / value detent */

static touch_diag_t s_diag = {0};

static esp_err_t pwm_init(void)
{
    ledc_timer_config_t timer_cfg = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = BL_LEDC_TIMER,
        .freq_hz = 10000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer_cfg));

    ledc_channel_config_t bl_cfg = {
        .gpio_num = BOARD_LCD_BL_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = BL_LEDC_CHANNEL,
        .timer_sel = BL_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&bl_cfg));

    ledc_channel_config_t led_cfg = {
        .gpio_num = BOARD_STATUS_LED_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LED_LEDC_CHANNEL,
        .timer_sel = BL_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&led_cfg));

    return ESP_OK;
}

esp_err_t display_set_backlight(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    uint32_t duty = (uint32_t)percent * LEDC_MAX_DUTY / 100U;
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, BL_LEDC_CHANNEL, duty));
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, BL_LEDC_CHANNEL);
}

esp_err_t display_set_status_led(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    uint32_t duty = (uint32_t)percent * LEDC_MAX_DUTY / 100U;
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LED_LEDC_CHANNEL, duty));
    return ledc_update_duty(LEDC_LOW_SPEED_MODE, LED_LEDC_CHANNEL);
}

int32_t display_consume_ring_delta(void)
{
    int32_t d = s_ring_delta_accum;
    s_ring_delta_accum = 0;
    return d;
}

void display_get_touch_diag(touch_diag_t *out_diag)
{
    if (out_diag) {
        *out_diag = s_diag;
    }
}

/*
 * Intercept CST826 touch reads to apply the outer capacitive tuning ring
 * algorithm (r = 195..240 px) using polar angle delta (atan2f).
 */
static esp_lcd_touch_handle_t s_touch_handle = NULL;

static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    if (!s_touch_handle) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    uint16_t x[1] = {0};
    uint16_t y[1] = {0};
    uint16_t strength[1] = {0};
    uint8_t count = 0;

    esp_lcd_touch_read_data(s_touch_handle);
    bool touched = esp_lcd_touch_get_coordinates(s_touch_handle, x, y, strength, &count, 1);

    if (!touched || count == 0) {
        s_ring_active = false;
        s_ring_angle_accum = 0.0f;
        s_diag.pressed = false;
        s_diag.in_ring = false;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    int32_t px = (int32_t)x[0];
    int32_t py = (int32_t)y[0] + BOARD_TOUCH_Y_OFFSET;
    if (py < 0) py = 0;
    if (py >= BOARD_LCD_HEIGHT) py = BOARD_LCD_HEIGHT - 1;

    float dx = (float)(px - BOARD_LCD_CENTER_X);
    float dy = (float)(py - BOARD_LCD_CENTER_Y);
    float r = sqrtf(dx * dx + dy * dy);

    s_diag.last_x = px;
    s_diag.last_y = py;
    s_diag.last_r = (int32_t)r;
    s_diag.pressed = true;

    if (r >= (float)BOARD_TOUCH_RING_MIN_R) {
        float angle = atan2f(dy, dx);
        s_diag.in_ring = true;

        if (!s_ring_active) {
            s_ring_active = true;
            s_ring_last_angle = angle;
            s_ring_angle_accum = 0.0f;
        } else {
            float delta = angle - s_ring_last_angle;
            if (delta > (float)M_PI)  delta -= 2.0f * (float)M_PI;
            if (delta < -(float)M_PI) delta += 2.0f * (float)M_PI;
            s_ring_last_angle = angle;
            s_ring_angle_accum += delta;

            while (s_ring_angle_accum >= RING_DETENT_RAD) {
                s_ring_angle_accum -= RING_DETENT_RAD;
                s_ring_delta_accum += 1;
            }
            while (s_ring_angle_accum <= -RING_DETENT_RAD) {
                s_ring_angle_accum += RING_DETENT_RAD;
                s_ring_delta_accum -= 1;
            }
        }

        /* Suppress normal button clicks while dragging on the tuning ring */
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    s_ring_active = false;
    s_diag.in_ring = false;
    data->point.x = px;
    data->point.y = py;
    data->state = LV_INDEV_STATE_PRESSED;
}

/*
 * Exact verified ST7701S init sequence for Elecrow CrowPanel 2.1" (P021B002-IPS)
 * Source: Elecrow-RD repo st7701_type5_init_operations (Arduino_RGB_Display.h)
 */
static const st7701_lcd_init_cmd_t s_st7701_type5_init_cmds[] = {
    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x10}, 5, 0},
    {0xC0, (uint8_t[]){0x3B, 0x00}, 2, 0},
    {0xC1, (uint8_t[]){0x0B, 0x02}, 2, 0},
    {0xC2, (uint8_t[]){0x00, 0x02}, 2, 0},
    {0xCC, (uint8_t[]){0x10}, 1, 0},
    {0xCD, (uint8_t[]){0x08}, 1, 0},

    {0xB0, (uint8_t[]){0x02, 0x13, 0x1B, 0x0D, 0x10, 0x05, 0x08, 0x07,
                       0x07, 0x24, 0x04, 0x11, 0x0E, 0x2C, 0x33, 0x1D}, 16, 0},
    {0xB1, (uint8_t[]){0x05, 0x13, 0x1B, 0x0D, 0x11, 0x05, 0x08, 0x07,
                       0x07, 0x24, 0x04, 0x11, 0x0E, 0x2C, 0x33, 0x1D}, 16, 0},

    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x11}, 5, 0},
    {0xB0, (uint8_t[]){0x5D}, 1, 0},
    {0xB1, (uint8_t[]){0x43}, 1, 0},
    {0xB2, (uint8_t[]){0x81}, 1, 0},
    {0xB3, (uint8_t[]){0x80}, 1, 0},
    {0xB5, (uint8_t[]){0x43}, 1, 0},
    {0xB7, (uint8_t[]){0x85}, 1, 0},
    {0xB8, (uint8_t[]){0x20}, 1, 0},
    {0xC1, (uint8_t[]){0x78}, 1, 0},
    {0xC2, (uint8_t[]){0x78}, 1, 0},
    {0xD0, (uint8_t[]){0x88}, 1, 0},

    {0xE0, (uint8_t[]){0x00, 0x00, 0x02}, 3, 0},
    {0xE1, (uint8_t[]){0x03, 0xA0, 0x00, 0x00, 0x04, 0xA0, 0x00, 0x00, 0x00, 0x20, 0x20}, 11, 0},
    {0xE2, (uint8_t[]){0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 13, 0},
    {0xE3, (uint8_t[]){0x00, 0x00, 0x11, 0x00}, 4, 0},
    {0xE4, (uint8_t[]){0x22, 0x00}, 2, 0},
    {0xE5, (uint8_t[]){0x05, 0xEC, 0xA0, 0xA0, 0x07, 0xEE, 0xA0, 0xA0,
                       0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 16, 0},
    {0xE6, (uint8_t[]){0x00, 0x00, 0x11, 0x00}, 4, 0},
    {0xE7, (uint8_t[]){0x22, 0x00}, 2, 0},
    {0xE8, (uint8_t[]){0x06, 0xED, 0xA0, 0xA0, 0x08, 0xEF, 0xA0, 0xA0,
                       0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 16, 0},
    {0xEB, (uint8_t[]){0x00, 0x00, 0x40, 0x40, 0x00, 0x00, 0x00}, 7, 0},
    {0xED, (uint8_t[]){0xFF, 0xFF, 0xFF, 0xBA, 0x0A, 0xBF, 0x45, 0xFF,
                       0xFF, 0x54, 0xFB, 0xA0, 0xAB, 0xFF, 0xFF, 0xFF}, 16, 0},
    {0xEF, (uint8_t[]){0x10, 0x0D, 0x04, 0x08, 0x3F, 0x1F}, 6, 0},

    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x13}, 5, 0},
    {0xEF, (uint8_t[]){0x08}, 1, 0},

    {0xFF, (uint8_t[]){0x77, 0x01, 0x00, 0x00, 0x00}, 5, 0},
    {0x36, (uint8_t[]){0x00}, 1, 0}, /* RGB order matched via data_gpio_nums */
    {0x3A, (uint8_t[]){0x60}, 1, 0}, /* RGB666 interface as in Elecrow type5 */
    {0x11, NULL, 0, 120},            /* Sleep Out */
    {0x29, NULL, 0, 50},             /* Display On */
};

esp_err_t display_bringup_init(i2c_master_bus_handle_t i2c_bus,
                               lv_display_t **out_disp,
                               lv_indev_t **out_indev)
{
    ESP_ERROR_CHECK(pwm_init());

    ESP_LOGI(TAG, "Initializing ST7701 3-wire SPI control bus...");
    spi_line_config_t line_config = {
        .cs_io_type = IO_TYPE_GPIO,
        .cs_gpio_num = BOARD_LCD_SPI_CS,
        .scl_io_type = IO_TYPE_GPIO,
        .scl_gpio_num = BOARD_LCD_SPI_SCK,
        .sda_io_type = IO_TYPE_GPIO,
        .sda_gpio_num = BOARD_LCD_SPI_MOSI,
        .io_expander = NULL,
    };

    esp_lcd_panel_io_3wire_spi_config_t io_config = ST7701_PANEL_IO_3WIRE_SPI_CONFIG(line_config, 0);
    esp_lcd_panel_io_handle_t io_handle = NULL;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_3wire_spi(&io_config, &io_handle));

    ESP_LOGI(TAG, "Initializing ST7701 RGB565 panel (480x480, 2x PSRAM FB, %d-line bounce buffer)...",
             BOARD_LCD_BOUNCE_LINES);

    esp_lcd_rgb_panel_config_t rgb_config = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {
            .pclk_hz = BOARD_LCD_PCLK_HZ,
            .h_res = BOARD_LCD_WIDTH,
            .v_res = BOARD_LCD_HEIGHT,
            .hsync_pulse_width = BOARD_LCD_HSYNC_PW,
            .hsync_back_porch = BOARD_LCD_HSYNC_BP,
            .hsync_front_porch = BOARD_LCD_HSYNC_FP,
            .vsync_pulse_width = BOARD_LCD_VSYNC_PW,
            .vsync_back_porch = BOARD_LCD_VSYNC_BP,
            .vsync_front_porch = BOARD_LCD_VSYNC_FP,
            .flags = {
                .hsync_idle_low = 0,
                .vsync_idle_low = 0,
                .de_idle_high = 0,
                .pclk_active_neg = 0,
                .pclk_idle_high = 0,
            },
        },
        .data_width = 16,
        .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB565,
        .num_fbs = 2,
        .bounce_buffer_size_px = BOARD_LCD_WIDTH * BOARD_LCD_BOUNCE_LINES,
        .dma_burst_size = 64,
        .hsync_gpio_num = BOARD_LCD_RGB_HSYNC,
        .vsync_gpio_num = BOARD_LCD_RGB_VSYNC,
        .de_gpio_num = BOARD_LCD_RGB_DE,
        .pclk_gpio_num = BOARD_LCD_RGB_PCLK,
        .disp_gpio_num = GPIO_NUM_NC,
        /* LSB->MSB RGB565 mapping: B0..B4, G0..G5, R0..R4 (avoids R/B swap on ESP-IDF 5) */
        .data_gpio_nums = {
            BOARD_LCD_RGB_B0, BOARD_LCD_RGB_B1, BOARD_LCD_RGB_B2, BOARD_LCD_RGB_B3, BOARD_LCD_RGB_B4,
            BOARD_LCD_RGB_G0, BOARD_LCD_RGB_G1, BOARD_LCD_RGB_G2, BOARD_LCD_RGB_G3, BOARD_LCD_RGB_G4, BOARD_LCD_RGB_G5,
            BOARD_LCD_RGB_R0, BOARD_LCD_RGB_R1, BOARD_LCD_RGB_R2, BOARD_LCD_RGB_R3, BOARD_LCD_RGB_R4,
        },
        .flags = {
            .fb_in_psram = 1,
        },
    };

    st7701_vendor_config_t vendor_config = {
        .init_cmds = s_st7701_type5_init_cmds,
        .init_cmds_size = sizeof(s_st7701_type5_init_cmds) / sizeof(s_st7701_type5_init_cmds[0]),
        .rgb_config = &rgb_config,
        .flags = {
            .mirror_by_cmd = 0,
            .auto_del_panel_io = 1,
        },
    };

    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = GPIO_NUM_NC, /* Reset is handled via PCF8574 P4 */
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor_config,
    };

    esp_lcd_panel_handle_t panel_handle = NULL;
    ESP_ERROR_CHECK(esp_lcd_new_panel_st7701(io_handle, &panel_config, &panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));

    /* Initialize CST826 touch controller on shared I2C bus (0x15) */
    ESP_LOGI(TAG, "Initializing CST826 touch controller @ 0x%02X...", BOARD_I2C_ADDR_CST826);
    esp_lcd_panel_io_handle_t tp_io_handle = NULL;
    esp_lcd_panel_io_i2c_config_t tp_io_config = ESP_LCD_TOUCH_IO_I2C_CST826_CONFIG();
    tp_io_config.scl_speed_hz = BOARD_I2C_FREQ_HZ;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c_bus, &tp_io_config, &tp_io_handle));

    esp_lcd_touch_config_t tp_cfg = {
        .x_max = BOARD_LCD_WIDTH,
        .y_max = BOARD_LCD_HEIGHT,
        .rst_gpio_num = GPIO_NUM_NC, /* Reset handled via PCF8574 P0 */
        .int_gpio_num = GPIO_NUM_NC, /* INT routed to PCF8574 P2 */
        .levels = {
            .reset = 0,
            .interrupt = 0,
        },
        .flags = {
            .swap_xy = 0,
            .mirror_x = 0,
            .mirror_y = 0,
        },
    };
    esp_err_t tp_err = esp_lcd_touch_new_i2c_cst826(tp_io_handle, &tp_cfg, &s_touch_handle);
    if (tp_err != ESP_OK) {
        ESP_LOGW(TAG, "CST826 init failed (%s) — continuing without touch", esp_err_to_name(tp_err));
        s_touch_handle = NULL;
    }

    /* Initialize LVGL port */
    ESP_LOGI(TAG, "Starting esp_lvgl_port...");
    const lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    ESP_ERROR_CHECK(lvgl_port_init(&lvgl_cfg));

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io_handle,
        .panel_handle = panel_handle,
        .buffer_size = BOARD_LCD_WIDTH * BOARD_LCD_HEIGHT,
        .double_buffer = true,
        .hres = BOARD_LCD_WIDTH,
        .vres = BOARD_LCD_HEIGHT,
        .monochrome = false,
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
        .flags = {
            .buff_dma = false,
            .buff_spiram = true,
            .direct_mode = true,
        },
    };

    const lvgl_port_display_rgb_cfg_t rgb_disp_cfg = {
        .flags = {
            .bb_mode = true,
            .avoid_tearing = true,
        },
    };

    lv_display_t *disp = lvgl_port_add_disp_rgb(&disp_cfg, &rgb_disp_cfg);
    if (!disp) {
        ESP_LOGE(TAG, "lvgl_port_add_disp_rgb failed");
        return ESP_FAIL;
    }

    lv_indev_t *indev = NULL;
    if (lvgl_port_lock(0)) {
        indev = lv_indev_create();
        lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_read_cb(indev, touch_read_cb);
        lv_indev_set_display(indev, disp);
        lvgl_port_unlock();
    }

    /* Turn on backlight once display is initialized */
    ESP_ERROR_CHECK(display_set_backlight(85));
    ESP_ERROR_CHECK(display_set_status_led(15));

    if (out_disp) *out_disp = disp;
    if (out_indev) *out_indev = indev;

    ESP_LOGI(TAG, "Display bring-up complete");
    return ESP_OK;
}
