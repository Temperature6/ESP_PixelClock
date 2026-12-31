/**
 * @file pixel_font.h
 * @brief 32x16 点阵屏专用像素字库与迷你图标定义
 *
 * 提供三套针对 32x16 分辨率手工优化的只读位图字库：
 * - 3x5 迷你变宽字体：用于底栏温湿度、日期、星期缩写
 * - 5x7 标准清晰字体：用于主时钟 HH:MM、温湿度详情、状态 Toast 提示
 * - 6x11 大号圆角数字：用于全屏大时钟模式
 */

#ifndef PIXEL_FONT_H_
#define PIXEL_FONT_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 单个字形位图描述（按行存储，高位在左）
 */
typedef struct {
    uint8_t width;      /*!< 字形有效列宽（像素） */
    uint8_t height;     /*!< 字形行高（像素） */
    const uint8_t *rows;/*!< 行位图指针，每字节最低 width 位有效（bit(width-1) 为最左列） */
} pixel_glyph_t;

/**
 * @brief 查询 3x5 迷你字形（支持 0-9、A-Z、a-z 自动转大写及 : . - / % ° 空格）
 */
pixel_glyph_t pixel_font_get_3x5(char ch);

/**
 * @brief 计算字符串在 3x5 变宽字体下的总像素宽度（含 1px 字间距）
 */
int pixel_font_measure_3x5(const char *str);

/**
 * @brief 查询 5x7 标准字形（支持 0-9、A-Z、a-z 自动转大写及 : . - / % ° 空格）
 */
pixel_glyph_t pixel_font_get_5x7(char ch);

/**
 * @brief 计算字符串在 5x7 字体下的总像素宽度（含 1px 字间距）
 */
int pixel_font_measure_5x7(const char *str);

/**
 * @brief 查询 6x11 大号时钟数字字形（仅支持 '0'~'9'）
 */
pixel_glyph_t pixel_font_get_digit_6x11(char digit);

/** @brief 5x7 温度计图标（每行低 5 位有效） */
extern const uint8_t PIXEL_ICON_THERMO_5X7[7];

/** @brief 5x7 水滴湿度图标（每行低 5 位有效） */
extern const uint8_t PIXEL_ICON_DROP_5X7[7];

#ifdef __cplusplus
}
#endif

#endif /* PIXEL_FONT_H_ */
