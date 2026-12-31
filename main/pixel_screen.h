/**
 * @file pixel_screen.h
 * @brief 32x16 MAX7219 级联点阵屏虚拟帧缓冲与绘图驱动接口
 *
 * 向上提供统一的 (0..31, 0..15) 逻辑坐标绘图 API，向下通过脏块比对将变化
 * 的 8x8 区域经 SPI 高效推送到 8 颗级联 MAX7219 芯片。
 */

#ifndef PIXEL_SCREEN_H_
#define PIXEL_SCREEN_H_

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "max7219.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化 SPI 总线与 8 颗级联 MAX7219 点阵屏
 */
void pixel_init(void);

/**
 * @brief 硬件验证自检函数（兼容原有测试入口）
 */
void pixel_test(void);

/**
 * @brief 设置全部点阵屏亮度（0~15）
 *
 * @param[in] brightness 亮度等级（0 最暗，15 最亮）
 */
void pixel_screen_set_brightness(uint8_t brightness);

/**
 * @brief 清空内部 32x16 虚拟帧缓冲（需调用 pixel_screen_flush() 后生效）
 */
void pixel_screen_clear(void);

/**
 * @brief 在虚拟帧缓冲中绘制单个像素
 *
 * @param[in] x  横坐标（0..31，越界自动忽略）
 * @param[in] y  纵坐标（0..15，越界自动忽略）
 * @param[in] on true 点亮，false 熄灭
 */
void pixel_screen_set_pixel(int x, int y, bool on);

/**
 * @brief 绘制水平线段
 */
void pixel_screen_draw_hline(int x, int y, int len, bool on);

/**
 * @brief 填充矩形区域
 */
void pixel_screen_fill_rect(int x, int y, int w, int h, bool on);

/**
 * @brief 绘制自定义行位图（每行低 w 位有效，高位在左）
 */
void pixel_screen_draw_bitmap(int x, int y, int w, int h, const uint8_t *rows);

/**
 * @brief 使用 3x5 迷你字体绘制字符串
 *
 * @return 绘制完成后的右侧 X 坐标
 */
int pixel_screen_draw_str_3x5(int x, int y, const char *str);

/**
 * @brief 使用 5x7 标准字体绘制字符串
 *
 * @return 绘制完成后的右侧 X 坐标
 */
int pixel_screen_draw_str_5x7(int x, int y, const char *str);

/**
 * @brief 使用 6x11 大号圆角字体绘制单个数字
 */
void pixel_screen_draw_digit_6x11(int x, int y, char digit);

/**
 * @brief 将虚拟帧缓冲刷新至 8 颗 MAX7219 硬件（带脏块检测，仅刷新变化模块）
 *
 * @param[in] force_all true 强制全屏重刷，false 仅刷新有变化的 8x8 模块
 * @return ESP_OK 表示刷新成功
 */
esp_err_t pixel_screen_flush(bool force_all);

#ifdef __cplusplus
}
#endif

#endif /* PIXEL_SCREEN_H_ */
