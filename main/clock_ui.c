/**
 * @file clock_ui.c
 * @brief 32x16 点阵时钟多视图渲染引擎、按键交互处理与周期采样实现
 */

#include "clock_ui.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "aht_sensor.h"
#include "app_config.h"
#include "button_mgr.h"
#include "hardware_cfg.h"
#include "pixel_font.h"
#include "pixel_screen.h"
#include "wifi_time_mgr.h"
#include "ws2812.h"

static const char *TAG = "clock_ui";

#define UI_FRAME_MS             100     /*!< 10 Hz UI 刷新节拍 */
#define AHT_POLL_PERIOD_MS      5000    /*!< AHT20 温湿度 5 秒采样周期 */
#define AUTO_CYCLE_INTERVAL_MS  8000    /*!< 自动轮播视图 8 秒切换周期 */

static const char *WEEKDAY_STR[7] = {
    "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"
};

/* 点阵亮度快捷档位（短按 BTN_3 循环切换） */
static const uint8_t SCREEN_BRI_LEVELS[] = { 0, 2, 5, 9, 15 };
/* 氛围灯亮度快捷档位（长按 BTN_2 循环切换） */
static const uint8_t LED_BRI_LEVELS[]    = { 15, 40, 75, 110 };

static SemaphoreHandle_t s_toast_mutex = NULL;
static char s_toast_text[16]           = { 0 };
static int64_t s_toast_until_ms        = 0;

static uint8_t next_preset_level(uint8_t current, const uint8_t *levels, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (current < levels[i]) {
            return levels[i];
        }
    }
    return levels[0];
}

void clock_ui_show_toast(const char *text, uint32_t duration_ms)
{
    if (text == NULL) {
        return;
    }
    if (s_toast_mutex != NULL) {
        xSemaphoreTake(s_toast_mutex, portMAX_DELAY);
    }
    strncpy(s_toast_text, text, sizeof(s_toast_text) - 1);
    s_toast_text[sizeof(s_toast_text) - 1] = '\0';
    s_toast_until_ms = (esp_timer_get_time() / 1000) + (int64_t)duration_ms;
    if (s_toast_mutex != NULL) {
        xSemaphoreGive(s_toast_mutex);
    }
}

void clock_ui_reload_config(void)
{
    app_config_t cfg;
    app_config_get(&cfg);
    pixel_screen_set_brightness(cfg.screen_brightness);
    ws2812_set_mode((ws2812_mode_t)cfg.led_mode);
    ws2812_set_brightness(cfg.led_brightness);
}

/**
 * @brief 将 24 小时制转换为显示小时数，并返回是否为 PM
 */
static int format_display_hour(int hour24, bool hour_24, bool *is_pm)
{
    if (is_pm != NULL) {
        *is_pm = (hour24 >= 12);
    }
    if (hour_24) {
        return hour24;
    }
    int h = hour24 % 12;
    return (h == 0) ? 12 : h;
}

/**
 * @brief 在右上角绘制 2x2 像素 WiFi 状态指示点（已连常亮 / 连接慢闪 / AP 快闪）
 */
static void draw_wifi_indicator(uint32_t tick_100ms)
{
    wifi_state_t st = wifi_time_get_state();
    bool on = false;
    switch (st) {
        case WIFI_STATE_CONNECTED:
            on = true;
            break;
        case WIFI_STATE_CONNECTING:
            on = ((tick_100ms / 5) % 2) == 0; /* 0.5s 慢闪 */
            break;
        case WIFI_STATE_AP_PORTAL:
            on = ((tick_100ms / 2) % 2) == 0; /* 0.2s 快闪 */
            break;
        case WIFI_STATE_DISCONNECTED:
        default:
            on = false;
            break;
    }
    if (on) {
        pixel_screen_fill_rect(30, 1, 2, 2, true);
    }
}

/**
 * @brief 绘制上半区 5x7 时钟栏（HH:MM，冒号每 0.5 秒闪烁，右侧带状态点）
 */
static void draw_top_clock_5x7(const struct tm *tm_now, bool hour_24, uint32_t tick_100ms)
{
    bool is_pm = false;
    int disp_hour = format_display_hour(tm_now->tm_hour, hour_24, &is_pm);
    bool colon_on = ((tick_100ms / 5) % 2) == 0;

    char hh[16], mm[16];
    snprintf(hh, sizeof(hh), "%02u", (unsigned)(disp_hour % 100));
    snprintf(mm, sizeof(mm), "%02u", (unsigned)((tm_now->tm_min >= 0 ? tm_now->tm_min : 0) % 100));

    /* HH (x=2..12) + 冒号 (x=14..15) + MM (x=17..27) */
    pixel_screen_draw_str_5x7(2, 1, hh);
    if (colon_on) {
        pixel_screen_draw_str_5x7(14, 1, ":");
    }
    pixel_screen_draw_str_5x7(17, 1, mm);

    draw_wifi_indicator(tick_100ms);

    /* 12 小时制下，用右下角 1px 点标记 PM */
    if (!hour_24 && is_pm) {
        pixel_screen_fill_rect(30, 6, 2, 1, true);
    }
}

/**
 * @brief 视图 0：时钟 + 底部实时温湿度
 */
static void render_view_time_env(const struct tm *tm_now, const app_config_t *cfg, uint32_t tick)
{
    draw_top_clock_5x7(tm_now, cfg->hour_24, tick);

    aht_data_t env;
    aht_sensor_get_cached(&env);

    char line[32];
    if (env.valid) {
        snprintf(line, sizeof(line), "%.1f* %d%%", env.temperature, (int)(env.humidity + 0.5f));
        if (pixel_font_measure_3x5(line) > PIXEL_SCREEN_WIDTH) {
            snprintf(line, sizeof(line), "%d* %d%%",
                     (int)(env.temperature + (env.temperature >= 0 ? 0.5f : -0.5f)),
                     (int)(env.humidity + 0.5f));
        }
    } else {
        snprintf(line, sizeof(line), "--.-* --%%");
    }

    int w = pixel_font_measure_3x5(line);
    int x = (PIXEL_SCREEN_WIDTH - w) / 2;
    if (x < 0) x = 0;
    pixel_screen_draw_str_3x5(x, 10, line);
}

/**
 * @brief 视图 1：时钟 + 底部日期与星期（MM-DD + WWW）
 */
static void render_view_time_date(const struct tm *tm_now, const app_config_t *cfg, uint32_t tick)
{
    draw_top_clock_5x7(tm_now, cfg->hour_24, tick);

    char date_str[24];
    unsigned mon = (unsigned)((tm_now->tm_mon + 1 >= 0 ? tm_now->tm_mon + 1 : 0) % 100);
    unsigned day = (unsigned)((tm_now->tm_mday >= 0 ? tm_now->tm_mday : 0) % 100);
    snprintf(date_str, sizeof(date_str), "%02u-%02u", mon, day);

    int wday = (tm_now->tm_wday >= 0 && tm_now->tm_wday <= 6) ? tm_now->tm_wday : 0;
    /* 左侧日期 "12-31" 占 x=0..17 (18px)，右侧星期 "THU" 占 x=21..31 (11px) */
    pixel_screen_draw_str_3x5(0, 10, date_str);
    pixel_screen_draw_str_3x5(21, 10, WEEKDAY_STR[wday]);
}

/**
 * @brief 视图 2：全屏 6x11 大号圆角时钟 + 底部秒进度条
 */
static void render_view_big_clock(const struct tm *tm_now, const app_config_t *cfg, uint32_t tick)
{
    int disp_hour = format_display_hour(tm_now->tm_hour, cfg->hour_24, NULL);
    bool colon_on = ((tick / 5) % 2) == 0;

    char d0 = (char)('0' + (disp_hour / 10) % 10);
    char d1 = (char)('0' + (disp_hour % 10));
    char d2 = (char)('0' + (tm_now->tm_min / 10) % 10);
    char d3 = (char)('0' + (tm_now->tm_min % 10));

    pixel_screen_draw_digit_6x11(1, 2, d0);
    pixel_screen_draw_digit_6x11(8, 2, d1);
    if (colon_on) {
        pixel_screen_fill_rect(15, 4, 2, 2, true);
        pixel_screen_fill_rect(15, 9, 2, 2, true);
    }
    pixel_screen_draw_digit_6x11(18, 2, d2);
    pixel_screen_draw_digit_6x11(25, 2, d3);

    /* 底部 y=15 实时秒进度条（0..59 秒平滑映射到 1..32 像素） */
    int bar_len = ((tm_now->tm_sec + 1) * PIXEL_SCREEN_WIDTH) / 60;
    if (bar_len > PIXEL_SCREEN_WIDTH) {
        bar_len = PIXEL_SCREEN_WIDTH;
    }
    pixel_screen_draw_hline(0, 15, bar_len, true);
}

/**
 * @brief 视图 3：温湿度 5x7 大字详情（带温度计与水滴图标）
 */
static void render_view_env_detail(void)
{
    aht_data_t env;
    aht_sensor_get_cached(&env);

    char t_str[24];
    char h_str[24];
    if (env.valid) {
        snprintf(t_str, sizeof(t_str), "%.1fC", env.temperature);
        snprintf(h_str, sizeof(h_str), "%.1f%%", env.humidity);
    } else {
        snprintf(t_str, sizeof(t_str), "--.-C");
        snprintf(h_str, sizeof(h_str), "--.-%%");
    }

    /* 上行：温度计图标 (x=0..4) + 温度值 (x=6..31) */
    int tw = pixel_font_measure_5x7(t_str);
    if (tw <= 26) {
        pixel_screen_draw_bitmap(0, 0, 5, 7, PIXEL_ICON_THERMO_5X7);
        pixel_screen_draw_str_5x7(6, 0, t_str);
    } else {
        pixel_screen_draw_str_5x7((PIXEL_SCREEN_WIDTH - tw) / 2, 0, t_str);
    }

    /* 下行：水滴图标 (x=0..4) + 湿度值 (x=6..31) */
    int hw = pixel_font_measure_5x7(h_str);
    if (hw <= 26) {
        pixel_screen_draw_bitmap(0, 9, 5, 7, PIXEL_ICON_DROP_5X7);
        pixel_screen_draw_str_5x7(6, 9, h_str);
    } else {
        pixel_screen_draw_str_5x7((PIXEL_SCREEN_WIDTH - hw) / 2, 9, h_str);
    }
}

/**
 * @brief 处理按键事件并即时更新配置与视觉反馈
 */
static void handle_button_event(const button_event_t *evt)
{
    app_config_t cfg;
    app_config_get(&cfg);

    char toast[16] = { 0 };

    switch (evt->id) {
        case BTN_ID_1:
            if (evt->type == BTN_EVENT_SHORT_PRESS) {
                cfg.view_mode = (uint8_t)((cfg.view_mode + 1) % CLOCK_VIEW_COUNT);
                (void)app_config_save(&cfg);
                static const char *VIEW_NAMES[CLOCK_VIEW_COUNT] = {
                    "ENV", "DATE", "BIG", "SENS", "AUTO"
                };
                snprintf(toast, sizeof(toast), "%s", VIEW_NAMES[cfg.view_mode]);
                ESP_LOGI(TAG, "切换显示视图 -> %s", toast);
            } else {
                cfg.hour_24 = !cfg.hour_24;
                (void)app_config_save(&cfg);
                snprintf(toast, sizeof(toast), "%s", cfg.hour_24 ? "24H" : "12H");
                ESP_LOGI(TAG, "切换时间制式 -> %s", toast);
            }
            break;

        case BTN_ID_2:
            if (evt->type == BTN_EVENT_SHORT_PRESS) {
                cfg.led_mode = (uint8_t)((cfg.led_mode + 1) % WS2812_MODE_COUNT);
                ws2812_set_mode((ws2812_mode_t)cfg.led_mode);
                (void)app_config_save(&cfg);
                snprintf(toast, sizeof(toast), "%s", ws2812_mode_short_name((ws2812_mode_t)cfg.led_mode));
                ESP_LOGI(TAG, "切换氛围灯模式 -> %s", toast);
            } else {
                cfg.led_brightness = next_preset_level(
                    cfg.led_brightness, LED_BRI_LEVELS,
                    sizeof(LED_BRI_LEVELS) / sizeof(LED_BRI_LEVELS[0]));
                ws2812_set_brightness(cfg.led_brightness);
                (void)app_config_save(&cfg);
                snprintf(toast, sizeof(toast), "L%u", cfg.led_brightness);
                ESP_LOGI(TAG, "调节氛围灯亮度 -> %u", cfg.led_brightness);
            }
            break;

        case BTN_ID_3:
            if (evt->type == BTN_EVENT_SHORT_PRESS) {
                cfg.screen_brightness = next_preset_level(
                    cfg.screen_brightness, SCREEN_BRI_LEVELS,
                    sizeof(SCREEN_BRI_LEVELS) / sizeof(SCREEN_BRI_LEVELS[0]));
                pixel_screen_set_brightness(cfg.screen_brightness);
                (void)app_config_save(&cfg);
                snprintf(toast, sizeof(toast), "BR %u", cfg.screen_brightness);
                ESP_LOGI(TAG, "调节屏幕亮度 -> %u", cfg.screen_brightness);
            } else {
                bool next_ap = !wifi_time_is_ap_active();
                wifi_time_set_ap_mode(next_ap);
                snprintf(toast, sizeof(toast), "%s", next_ap ? "AP ON" : "STA");
                ESP_LOGI(TAG, "切换配网热点 -> %s", toast);
            }
            break;

        default:
            break;
    }

    if (toast[0] != '\0') {
        clock_ui_show_toast(toast, 1200);
    }
}

static void on_ntp_synced_notify(void)
{
    clock_ui_show_toast("SYNC", 1500);
}

/**
 * @brief AHT20 独立低优先级采样任务（每 5 秒刷新一次温湿度缓存，避免阻塞 UI 渲染）
 */
static void aht_poll_task(void *arg)
{
    (void)arg;
    while (1) {
        (void)aht_sensor_update();
        vTaskDelay(pdMS_TO_TICKS(AHT_POLL_PERIOD_MS));
    }
}

/**
 * @brief 点阵屏主 UI 与事件分发任务（10 Hz）
 */
static void ui_render_task(void *arg)
{
    (void)arg;
    uint32_t tick = 0;

    while (1) {
        /* 1. 轮询网络时间模块待处理事件（安全回写 RTC） */
        wifi_time_mgr_poll();

        /* 2. 消费所有已到达的按键事件 */
        button_event_t evt;
        while (button_mgr_poll_event(&evt, 0)) {
            handle_button_event(&evt);
        }

        /* 3. 清空帧缓冲并渲染当前页面或 Toast 覆盖 */
        pixel_screen_clear();

        int64_t now_ms = esp_timer_get_time() / 1000;
        char toast_copy[16] = { 0 };
        bool show_toast = false;

        if (s_toast_mutex != NULL) {
            xSemaphoreTake(s_toast_mutex, portMAX_DELAY);
            if (now_ms < s_toast_until_ms && s_toast_text[0] != '\0') {
                strncpy(toast_copy, s_toast_text, sizeof(toast_copy) - 1);
                show_toast = true;
            }
            xSemaphoreGive(s_toast_mutex);
        }

        if (show_toast) {
            int w = pixel_font_measure_5x7(toast_copy);
            int x = (PIXEL_SCREEN_WIDTH - w) / 2;
            if (x < 0) x = 0;
            pixel_screen_draw_str_5x7(x, 4, toast_copy);
        } else {
            app_config_t cfg;
            app_config_get(&cfg);

            time_t now = 0;
            struct tm tm_now;
            time(&now);
            localtime_r(&now, &tm_now);

            clock_view_mode_t active_view = (clock_view_mode_t)cfg.view_mode;
            if (active_view == CLOCK_VIEW_AUTO_CYCLE) {
                active_view = (clock_view_mode_t)((now_ms / AUTO_CYCLE_INTERVAL_MS) % 4);
            }

            switch (active_view) {
                case CLOCK_VIEW_TIME_DATE:
                    render_view_time_date(&tm_now, &cfg, tick);
                    break;
                case CLOCK_VIEW_BIG_CLOCK:
                    render_view_big_clock(&tm_now, &cfg, tick);
                    break;
                case CLOCK_VIEW_ENV_DETAIL:
                    render_view_env_detail();
                    break;
                case CLOCK_VIEW_TIME_ENV:
                default:
                    render_view_time_env(&tm_now, &cfg, tick);
                    break;
            }
        }

        /* 4. 仅刷新发生变化的 8x8 模块 */
        (void)pixel_screen_flush(false);

        tick++;
        vTaskDelay(pdMS_TO_TICKS(UI_FRAME_MS));
    }
}

void clock_ui_play_boot_anim(void)
{
    /* 逐列扫屏点亮，顺便作为上电自检 */
    for (int x = 0; x < PIXEL_SCREEN_WIDTH; x += 2) {
        pixel_screen_clear();
        pixel_screen_fill_rect(0, 0, x + 2, PIXEL_SCREEN_HEIGHT, true);
        (void)pixel_screen_flush(false);
        vTaskDelay(pdMS_TO_TICKS(18));
    }

    pixel_screen_clear();
    const char *title = "CLOCK";
    int x = (PIXEL_SCREEN_WIDTH - pixel_font_measure_5x7(title)) / 2;
    pixel_screen_draw_str_5x7(x, 4, title);
    (void)pixel_screen_flush(true);
    vTaskDelay(pdMS_TO_TICKS(700));
}

void clock_ui_start(void)
{
    if (s_toast_mutex == NULL) {
        s_toast_mutex = xSemaphoreCreateMutex();
    }

    wifi_time_set_callbacks(clock_ui_reload_config, on_ntp_synced_notify);
    clock_ui_reload_config();

    xTaskCreate(aht_poll_task, "aht_poll", 3072, NULL, 2, NULL);
    xTaskCreate(ui_render_task, "clock_ui", 4096, NULL, 4, NULL);

    ESP_LOGI(TAG, "桌面时钟 UI 与温湿度后台任务已启动");
}
