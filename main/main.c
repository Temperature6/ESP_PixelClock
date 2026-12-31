/**
 * @file main.c
 * @brief ESP_PixelClock 主程序入口
 *
 * 基于 ESP32-C3 与 8 颗级联 MAX7219 (32x16 点阵屏) 的桌面时钟：
 * - WiFi STA 联网 + SoftAP 网页配网/控制面板 + SNTP 自动校时
 * - PCF8563T 片外 RTC 掉电走时与 NTP 双向同步
 * - AHT20 温湿度采集与多视图实时显示
 * - 12 颗 WS2812B 彩色氛围灯（支持彩虹/呼吸/温度联动/极光等模式）
 * - 3 路独立按键短按/长按交互与 NVS 掉电配置持久化
 */

#include <stdio.h>
#include <i2cdev.h>
#include "esp_log.h"

#include "aht_sensor.h"
#include "app_config.h"
#include "button_mgr.h"
#include "clock_ui.h"
#include "pixel_screen.h"
#include "rtc_pcf8563.h"
#include "wifi_time_mgr.h"
#include "ws2812.h"

static const char *TAG = "pixel_clock";

void app_main(void)
{
    ESP_LOGI(TAG, "=== ESP_PixelClock 启动 ===");

    /* 1. 初始化 NVS 并加载持久化用户配置 */
    ESP_ERROR_CHECK(app_config_init());
    app_config_t cfg;
    app_config_get(&cfg);

    /* 2. 初始化共享 I2C0 总线、PCF8563T 实时时钟与 AHT20 温湿度传感器 */
    ESP_ERROR_CHECK(i2cdev_init());
    (void)rtc_pcf8563_init();
    wifi_time_init_timezone_and_rtc();
    aht_sensor_init();

    /* 3. 初始化 32x16 点阵屏并应用已保存的亮度，播放开机动画 */
    pixel_init();
    pixel_screen_set_brightness(cfg.screen_brightness);
    clock_ui_play_boot_anim();

    /* 4. 初始化并启动 WS2812B 彩色氛围灯后台引擎 */
    ws2812_init();
    ws2812_start((ws2812_mode_t)cfg.led_mode, cfg.led_brightness);

    /* 5. 初始化 3 路独立按键消抖与事件管理 */
    ESP_ERROR_CHECK(button_mgr_init());

    /* 6. 启动 WiFi 联网 / SoftAP 网页配网与 SNTP 校时 */
    ESP_ERROR_CHECK(wifi_time_mgr_init());

    /* 7. 启动点阵时钟 UI 渲染与温湿度周期采样任务 */
    clock_ui_start();

    ESP_LOGI(TAG, "所有子系统启动完成");
}
