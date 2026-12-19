#pragma once

#include "driver/gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

/* =========================================================================
 * Elecrow CrowPanel 2.1" HMI ESP32-S3 Rotary Display (480x480 IPS Round)
 * Reference: docs/hardware/CROWPANEL_21_REFERENCE.md
 * ========================================================================= */

/* Display resolution */
#define BOARD_LCD_WIDTH             480
#define BOARD_LCD_HEIGHT            480
#define BOARD_LCD_CENTER_X          240
#define BOARD_LCD_CENTER_Y          240

/* Outer capacitive tuning ring zone (pixels from center) */
#define BOARD_TOUCH_RING_MIN_R      195
#define BOARD_TOUCH_RING_MAX_R      240

/* CST826 Touch vertical offset quirk (verify during Phase 2 bring-up) */
#define BOARD_TOUCH_Y_OFFSET        (-20)
#define BOARD_TOUCH_DEADBAND_PX     4

/* ST7701 3-wire 9-bit SPI init bus */
#define BOARD_LCD_SPI_CS            GPIO_NUM_16
#define BOARD_LCD_SPI_SCK           GPIO_NUM_2
#define BOARD_LCD_SPI_MOSI          GPIO_NUM_1

/* ST7701 RGB parallel sync signals */
#define BOARD_LCD_RGB_DE            GPIO_NUM_40
#define BOARD_LCD_RGB_VSYNC         GPIO_NUM_7
#define BOARD_LCD_RGB_HSYNC         GPIO_NUM_15
#define BOARD_LCD_RGB_PCLK          GPIO_NUM_41

/* ST7701 16-bit RGB data lines (R0..R4, G0..G5, B0..B4) */
#define BOARD_LCD_RGB_R0            GPIO_NUM_46
#define BOARD_LCD_RGB_R1            GPIO_NUM_3
#define BOARD_LCD_RGB_R2            GPIO_NUM_8
#define BOARD_LCD_RGB_R3            GPIO_NUM_18
#define BOARD_LCD_RGB_R4            GPIO_NUM_17

#define BOARD_LCD_RGB_G0            GPIO_NUM_14
#define BOARD_LCD_RGB_G1            GPIO_NUM_13
#define BOARD_LCD_RGB_G2            GPIO_NUM_12
#define BOARD_LCD_RGB_G3            GPIO_NUM_11
#define BOARD_LCD_RGB_G4            GPIO_NUM_10
#define BOARD_LCD_RGB_G5            GPIO_NUM_9

#define BOARD_LCD_RGB_B0            GPIO_NUM_5
#define BOARD_LCD_RGB_B1            GPIO_NUM_45
#define BOARD_LCD_RGB_B2            GPIO_NUM_48
#define BOARD_LCD_RGB_B3            GPIO_NUM_47
#define BOARD_LCD_RGB_B4            GPIO_NUM_21

/* Verified ST7701S RGB timings (Elecrow factory defaults) */
#define BOARD_LCD_PCLK_HZ           (12 * 1000 * 1000)
#define BOARD_LCD_HSYNC_FP          10
#define BOARD_LCD_HSYNC_PW          4
#define BOARD_LCD_HSYNC_BP          20
#define BOARD_LCD_VSYNC_FP          10
#define BOARD_LCD_VSYNC_PW          4
#define BOARD_LCD_VSYNC_BP          20
#define BOARD_LCD_BOUNCE_LINES      20

/* Backlight & onboard status LED (LEDC PWM, active-high) */
#define BOARD_LCD_BL_GPIO           GPIO_NUM_6
#define BOARD_STATUS_LED_GPIO       GPIO_NUM_43

/* Shared I2C bus (CST826 @ 0x15, PCF8574 @ 0x21) */
#define BOARD_I2C_PORT              I2C_NUM_0
#define BOARD_I2C_SDA_GPIO          GPIO_NUM_38
#define BOARD_I2C_SCL_GPIO          GPIO_NUM_39
#define BOARD_I2C_FREQ_HZ           100000

#define BOARD_I2C_ADDR_CST826       0x15
#define BOARD_I2C_ADDR_PCF8574      0x21

/* PCF8574 bit assignments */
#define PCF8574_BIT_TP_RST          (1U << 0)   /* P0: CST826 Reset */
#define PCF8574_BIT_TP_INT          (1U << 2)   /* P2: CST826 INT */
#define PCF8574_BIT_LCD_PWR         (1U << 3)   /* P3: LCD Power Enable */
#define PCF8574_BIT_LCD_RST         (1U << 4)   /* P4: LCD Reset */
#define PCF8574_BIT_ENC_SW          (1U << 5)   /* P5: Knob push (PTT Hold, Active-LOW) */

/* EC28A Rotary Encoder quadrature signals (hardware PCNT) */
#define BOARD_ENC_A_GPIO            GPIO_NUM_42
#define BOARD_ENC_B_GPIO            GPIO_NUM_4

#ifdef __cplusplus
}
#endif
