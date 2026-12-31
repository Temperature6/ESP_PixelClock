/**
 * @file hardware_cfg.h
 * @brief ESP_PixelClock 硬件引脚与板级外设参数统一配置
 *
 * 所有引脚编号严格对应原理图及 PCB 网表 (ESPC3-12-N4)：
 * - 32x16 点阵屏：8 颗 MAX7219EWG+T 级联驱动 8 块 SZ420788N/64 8x8 点阵
 * - 彩色氛围灯：12 颗 WS2812B-MINI-V6 (U18~U25, U27~U30)
 * - I2C 总线：AHT20-F 温湿度传感器 (0x38) + PCF8563T 实时时钟 (0x51)
 * - 独立按键：BTN_1 / BTN_2 / BTN_3（板载 10K 上拉 + 100nF 消抖，低电平有效）
 */

#ifndef HARDWARE_CFG_H_
#define HARDWARE_CFG_H_

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "driver/i2c_types.h"

/* ============================================================================
 * MAX7219 32x16 点阵屏配置（4 列 x 2 行 = 8 块 8x8 点阵级联）
 * ============================================================================ */
#define PIXEL_SCREEN_COLS           4           /*!< 横向 8x8 点阵模块数量 */
#define PIXEL_SCREEN_ROWS           2           /*!< 纵向 8x8 点阵模块数量 */
#define PIXEL_SCREEN_WIDTH          (PIXEL_SCREEN_COLS * 8)  /*!< 屏幕总宽度：32 像素 */
#define PIXEL_SCREEN_HEIGHT         (PIXEL_SCREEN_ROWS * 8)  /*!< 屏幕总高度：16 像素 */

#define MAX7219_CASCADE_SIZE        (PIXEL_SCREEN_COLS * PIXEL_SCREEN_ROWS) /*!< 级联芯片数：8 */
#define MAX7219_SPI_HOST            SPI2_HOST
#define MAX7219_SPI_SCK             GPIO_NUM_2  /*!< ESPC3-12 Pin 4  (IO2) */
#define MAX7219_SPI_MOSI            GPIO_NUM_3  /*!< ESPC3-12 Pin 5  (IO3) */
#define MAX7219_SPI_CS              GPIO_NUM_7  /*!< ESPC3-12 Pin 13 (IO7) */
#define MAX7219_SPI_FREQ            (1 * 1000 * 1000) /*!< 1 MHz（长飞线测试时可降至 100kHz） */

/**
 * @brief 8 块 8x8 点阵在 PCB 上的物理级联排布模式
 *
 * - 0 (PIXEL_LAYOUT_Z_ORDER)：Z 字形逐行排布
 *       上排从左到右为第 1~4 块 (U1, U3, U5, U8)，下排从左到右为第 5~8 块 (U10, U12, U14, U16)
 * - 1 (PIXEL_LAYOUT_SERPENTINE)：S 字形蛇形排布
 *       上排从左到右为第 1~4 块，下排从右到左为第 5~8 块（且下排旋转 180°）
 * - 2 (PIXEL_LAYOUT_Z_ORDER_BOTTOM_UP)：下排先级联（左下到右下为第 1~4 块，左上到右上为第 5~8 块）
 *
 * 如实板走线方向不同，直接修改下方宏定义或在 pixel_screen.c 中微调映射表即可。
 */
#define PIXEL_LAYOUT_Z_ORDER            0
#define PIXEL_LAYOUT_SERPENTINE         1
#define PIXEL_LAYOUT_Z_ORDER_BOTTOM_UP  2
#define PIXEL_SCREEN_LAYOUT             PIXEL_LAYOUT_Z_ORDER

/* 单块 8x8 点阵额外旋转角度（0 / 90 / 180 / 270，用于适配不同贴装方向） */
#define PIXEL_MODULE_ROTATION_DEG       0

/* ============================================================================
 * WS2812B 彩色氛围灯配置（网表实装 U18~U25, U27~U30 共 12 颗）
 * ============================================================================ */
#define WS2812_GPIO                 GPIO_NUM_19 /*!< ESPC3-12 Pin 20 (IO19) */
#define WS2812_LED_NUM              12          /*!< 氛围灯珠数量（外接测试灯带可改为 16） */
#define WS2812_RMT_RES_HZ           (10 * 1000 * 1000)

/* ============================================================================
 * I2C 总线与外设地址配置（AHT20-F + PCF8563T 共用 I2C0，板载 4.7K 上拉）
 * ============================================================================ */
#define I2C_BUS_PORT                I2C_NUM_0
#define I2C_BUS_SDA                 GPIO_NUM_4  /*!< ESPC3-12 Pin 6 (IO4) */
#define I2C_BUS_SCL                 GPIO_NUM_5  /*!< ESPC3-12 Pin 7 (IO5) */
#define I2C_BUS_FREQ_HZ             100000      /*!< 标准模式 100 kHz */

#define PCF8563_I2C_ADDR            0x51        /*!< PCF8563T 固定 7-bit I2C 地址 */

/* ============================================================================
 * 按键 GPIO 配置（外部 10K 上拉 + 100nF 硬件消抖，按下拉低）
 * ============================================================================ */
#define BTN_1_GPIO                  GPIO_NUM_18 /*!< SW1：模式切换 / 长按切换 12/24H */
#define BTN_2_GPIO                  GPIO_NUM_10 /*!< SW2：氛围灯模式 / 长按调灯亮度 */
#define BTN_3_GPIO                  GPIO_NUM_8  /*!< SW3：点阵亮度 / 长按开关配网热点 */
#define BTN_ACTIVE_LEVEL            0           /*!< 按下为低电平 */

#endif /* HARDWARE_CFG_H_ */
