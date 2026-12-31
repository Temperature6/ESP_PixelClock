/**
 * @file ws2812.h
 * @brief WS2812B 彩色氛围灯效果引擎接口（非阻塞后台动画任务）
 */

#ifndef WS2812_H_
#define WS2812_H_

#include <stdint.h>
#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief WS2812 系统状态临时指示（如 WiFi 配网闪烁 / NTP 同步成功反馈）
 */
typedef enum {
    WS2812_HINT_NONE = 0,       /*!< 无临时状态覆盖，按正常氛围灯模式渲染 */
    WS2812_HINT_AP_CONFIG,      /*!< 配网热点模式：柔和蓝色呼吸提示 */
    WS2812_HINT_NTP_SYNCED,     /*!< NTP 校时成功：绿色快闪反馈（自动持续约 1.5s） */
} ws2812_hint_t;

/**
 * @brief 初始化 RMT 外设与 WS2812B 灯带
 */
void ws2812_init(void);

/**
 * @brief 启动后台非阻塞氛围灯渲染任务（约 30 FPS）
 *
 * @param[in] init_mode       初始氛围灯模式
 * @param[in] init_brightness 初始亮度（0~120）
 */
void ws2812_start(ws2812_mode_t init_mode, uint8_t init_brightness);

/**
 * @brief 动态切换氛围灯效果模式
 */
void ws2812_set_mode(ws2812_mode_t mode);

/**
 * @brief 动态调节氛围灯最大亮度（0~120）
 */
void ws2812_set_brightness(uint8_t brightness);

/**
 * @brief 设置临时状态指示效果（例如配网蓝闪或同步绿闪）
 *
 * @param[in] hint        指示类型
 * @param[in] duration_ms 持续时间（ms；0 表示持续到显式清除为 WS2812_HINT_NONE）
 */
void ws2812_set_hint(ws2812_hint_t hint, uint32_t duration_ms);

/**
 * @brief 获取模式简短英文标签（供 32x16 点阵屏 Toast 显示）
 */
const char *ws2812_mode_short_name(ws2812_mode_t mode);

/**
 * @brief 保留的硬件跑马灯测试函数（阻塞死循环，仅用于硬件单测）
 */
void ws2812_test(void);

#ifdef __cplusplus
}
#endif

#endif /* WS2812_H_ */
