/**
 * @file app_config.h
 * @brief 应用配置 NVS 持久化管理模块
 *
 * 负责统一保存和读取 WiFi 凭据、显示模式、点阵亮度、氛围灯模式与亮度、
 * 12/24 小时制等用户设置，支持多线程安全访问。
 */

#ifndef APP_CONFIG_H_
#define APP_CONFIG_H_

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 点阵屏主显示视图模式
 */
typedef enum {
    CLOCK_VIEW_TIME_ENV = 0,    /*!< 时钟 + 底部实时温湿度（默认主界面） */
    CLOCK_VIEW_TIME_DATE,       /*!< 时钟 + 底部日期与星期 */
    CLOCK_VIEW_BIG_CLOCK,       /*!< 全屏大号时钟 + 底部秒进度条 */
    CLOCK_VIEW_ENV_DETAIL,      /*!< 温湿度大字详情界面 */
    CLOCK_VIEW_AUTO_CYCLE,      /*!< 自动轮播模式（每 8 秒切换视图） */
    CLOCK_VIEW_COUNT
} clock_view_mode_t;

/**
 * @brief WS2812 彩色氛围灯效果模式
 */
typedef enum {
    WS2812_MODE_RAINBOW = 0,    /*!< 彩虹流光渐变 */
    WS2812_MODE_BREATH_WARM,    /*!< 暖色呼吸灯 */
    WS2812_MODE_TEMP_LINK,      /*!< 温度联动变色（冷蓝 -> 舒适绿 -> 暖红） */
    WS2812_MODE_AURORA,         /*!< 极光蓝绿紫流动 */
    WS2812_MODE_STATIC_CYAN,    /*!< 静谧青色常亮 */
    WS2812_MODE_OFF,            /*!< 关闭氛围灯 */
    WS2812_MODE_COUNT
} ws2812_mode_t;

/**
 * @brief 应用运行时及 NVS 持久化配置结构体
 */
typedef struct {
    char wifi_ssid[33];         /*!< WiFi SSID（最多 32 字节 + '\0'） */
    char wifi_pass[65];         /*!< WiFi 密码（最多 64 字节 + '\0'） */
    uint8_t screen_brightness;  /*!< MAX7219 点阵亮度（0~15） */
    uint8_t led_mode;           /*!< 氛围灯模式（ws2812_mode_t） */
    uint8_t led_brightness;     /*!< 氛围灯最大亮度（0~120） */
    uint8_t view_mode;          /*!< 点阵显示模式（clock_view_mode_t） */
    bool hour_24;               /*!< true = 24 小时制，false = 12 小时制 */
} app_config_t;

/**
 * @brief 初始化 NVS 并加载持久化配置（首次开机或损坏时自动恢复默认值）
 *
 * @return ESP_OK 表示成功
 */
esp_err_t app_config_init(void);

/**
 * @brief 线程安全地获取当前配置副本
 *
 * @param[out] out 输出配置结构体指针
 */
void app_config_get(app_config_t *out);

/**
 * @brief 更新并持久化完整配置到 NVS
 *
 * @param[in] cfg 新的配置内容
 * @return ESP_OK 表示保存成功
 */
esp_err_t app_config_save(const app_config_t *cfg);

/**
 * @brief 仅更新并保存 WiFi SSID 与密码
 *
 * @param[in] ssid WiFi 名称
 * @param[in] pass WiFi 密码（开放网络可传空串 ""）
 * @return ESP_OK 表示保存成功
 */
esp_err_t app_config_set_wifi(const char *ssid, const char *pass);

#ifdef __cplusplus
}
#endif

#endif /* APP_CONFIG_H_ */
