/**
 * @file ws2812.c
 * @brief 12 颗 WS2812B 彩色氛围灯动画引擎实现
 *
 * 支持 6 种氛围灯效果：彩虹流光、暖色呼吸、AHT20 温度联动变色、极光渐变、
 * 静谧青色常亮与关闭，并支持配网/校时状态短时视觉反馈。
 */

#include "ws2812.h"

#include <math.h>
#include <led_strip.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "aht_sensor.h"
#include "hardware_cfg.h"

static const char *TAG = "ws2812";

#define WS2812_FRAME_MS     33      /*!< 约 30 FPS 刷新周期 */
#define WS2812_MAX_LIMIT    120     /*!< 亮度上限，兼顾亮度与 USB 5V 峰值电流安全 */

static led_strip_handle_t s_strip = NULL;
static SemaphoreHandle_t s_led_mutex = NULL;
static ws2812_mode_t s_mode = WS2812_MODE_RAINBOW;
static uint8_t s_brightness = 40;
static ws2812_hint_t s_hint = WS2812_HINT_NONE;
static int64_t s_hint_until_ms = 0;

void ws2812_init(void)
{
    if (s_led_mutex == NULL) {
        s_led_mutex = xSemaphoreCreateMutex();
    }

    led_strip_config_t strip_config = {
        .strip_gpio_num         = WS2812_GPIO,
        .max_leds               = WS2812_LED_NUM,
        .led_model              = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
        .flags = {
            .invert_out = false,
        },
    };

    led_strip_rmt_config_t rmt_config = {
        .clk_src           = RMT_CLK_SRC_DEFAULT,
        .resolution_hz     = WS2812_RMT_RES_HZ,
        .mem_block_symbols = 64,
        .flags = {
            .with_dma = false,
        },
    };

    ESP_ERROR_CHECK(led_strip_new_rmt_device(
        &strip_config,
        &rmt_config,
        &s_strip
    ));

    ESP_ERROR_CHECK(led_strip_clear(s_strip));
    ESP_LOGI(TAG, "WS2812B 初始化完成 (GPIO%d, LEDs=%d)", WS2812_GPIO, WS2812_LED_NUM);
}

/**
 * @brief 将当前实时温度 (16°C ~ 32°C) 线性映射为 HSV 色相 (冰蓝 220° -> 翠绿 120° -> 暖红 0°)
 */
static uint16_t temperature_to_hue(float temp_c)
{
    const float t_min = 16.0f;
    const float t_max = 32.0f;
    if (temp_c < t_min) {
        temp_c = t_min;
    } else if (temp_c > t_max) {
        temp_c = t_max;
    }
    float ratio = (temp_c - t_min) / (t_max - t_min);
    return (uint16_t)((1.0f - ratio) * 220.0f);
}

static void ws2812_render_task(void *arg)
{
    (void)arg;
    uint32_t frame = 0;

    while (1) {
        ws2812_mode_t mode;
        uint8_t bright;
        ws2812_hint_t hint;
        int64_t now_ms = esp_timer_get_time() / 1000;

        xSemaphoreTake(s_led_mutex, portMAX_DELAY);
        if (s_hint != WS2812_HINT_NONE && s_hint_until_ms > 0 && now_ms >= s_hint_until_ms) {
            s_hint = WS2812_HINT_NONE;
            s_hint_until_ms = 0;
        }
        mode   = s_mode;
        bright = s_brightness;
        hint   = s_hint;
        xSemaphoreGive(s_led_mutex);

        if (hint == WS2812_HINT_AP_CONFIG) {
            /* 配网热点模式：柔和天蓝色呼吸灯 */
            float wave = 0.5f * (1.0f - cosf((float)(frame % 60) * (2.0f * 3.1415926f / 60.0f)));
            uint8_t val = (uint8_t)(8 + wave * (bright > 20 ? bright : 40));
            for (uint32_t i = 0; i < WS2812_LED_NUM; i++) {
                led_strip_set_pixel_hsv(s_strip, i, 210, 230, val);
            }
        } else if (hint == WS2812_HINT_NTP_SYNCED) {
            /* NTP 同步成功反馈：翡翠绿脉动 */
            float wave = 0.5f * (1.0f - cosf((float)(frame % 20) * (2.0f * 3.1415926f / 20.0f)));
            uint8_t val = (uint8_t)(10 + wave * (bright > 25 ? bright : 45));
            for (uint32_t i = 0; i < WS2812_LED_NUM; i++) {
                led_strip_set_pixel_hsv(s_strip, i, 130, 240, val);
            }
        } else {
            switch (mode) {
                case WS2812_MODE_RAINBOW: {
                    /* 彩虹流光：灯珠间均匀分布色相并顺时针缓慢旋转 */
                    uint16_t base_hue = (uint16_t)((frame * 2) % 360);
                    for (uint32_t i = 0; i < WS2812_LED_NUM; i++) {
                        uint16_t hue = (uint16_t)((base_hue + i * (360 / WS2812_LED_NUM)) % 360);
                        led_strip_set_pixel_hsv(s_strip, i, hue, 240, bright);
                    }
                    break;
                }
                case WS2812_MODE_BREATH_WARM: {
                    /* 暖琥珀色呼吸灯，适合桌面夜间伴睡氛围 */
                    float phase = (float)(frame % 150) * (2.0f * 3.1415926f / 150.0f);
                    float wave = 0.5f * (1.0f - cosf(phase));
                    uint8_t val = (uint8_t)((bright * 0.15f) + wave * (bright * 0.85f));
                    for (uint32_t i = 0; i < WS2812_LED_NUM; i++) {
                        led_strip_set_pixel_hsv(s_strip, i, 28, 210, val);
                    }
                    break;
                }
                case WS2812_MODE_TEMP_LINK: {
                    /* AHT20 温度联动氛围灯：随环境温度渐变色相并叠加轻微呼吸感 */
                    aht_data_t env;
                    aht_sensor_get_cached(&env);
                    uint16_t hue = env.valid ? temperature_to_hue(env.temperature) : 190;
                    float phase = (float)(frame % 120) * (2.0f * 3.1415926f / 120.0f);
                    float wave = 0.7f + 0.3f * sinf(phase);
                    uint8_t val = (uint8_t)(bright * wave);
                    for (uint32_t i = 0; i < WS2812_LED_NUM; i++) {
                        led_strip_set_pixel_hsv(s_strip, i, hue, 235, val);
                    }
                    break;
                }
                case WS2812_MODE_AURORA: {
                    /* 极光流动：青绿 (150°) ~ 蓝紫 (275°) 之间波浪过渡 */
                    for (uint32_t i = 0; i < WS2812_LED_NUM; i++) {
                        float t = (float)frame * 0.05f + (float)i * 0.45f;
                        float wave = 0.5f * (1.0f + sinf(t));
                        uint16_t hue = (uint16_t)(150.0f + wave * 125.0f);
                        uint8_t val = (uint8_t)(bright * (0.45f + 0.55f * (0.5f + 0.5f * cosf(t * 0.7f))));
                        led_strip_set_pixel_hsv(s_strip, i, hue, 225, val);
                    }
                    break;
                }
                case WS2812_MODE_STATIC_CYAN: {
                    /* 静谧青色常亮 */
                    for (uint32_t i = 0; i < WS2812_LED_NUM; i++) {
                        led_strip_set_pixel_hsv(s_strip, i, 195, 190, bright);
                    }
                    break;
                }
                case WS2812_MODE_OFF:
                default:
                    led_strip_clear(s_strip);
                    break;
            }
        }

        if (hint != WS2812_HINT_NONE || mode != WS2812_MODE_OFF) {
            (void)led_strip_refresh(s_strip);
        }

        frame++;
        vTaskDelay(pdMS_TO_TICKS(WS2812_FRAME_MS));
    }
}

void ws2812_start(ws2812_mode_t init_mode, uint8_t init_brightness)
{
    ws2812_set_mode(init_mode);
    ws2812_set_brightness(init_brightness);
    xTaskCreate(ws2812_render_task, "ws2812_fx", 3072, NULL, 3, NULL);
}

void ws2812_set_mode(ws2812_mode_t mode)
{
    if (mode >= WS2812_MODE_COUNT) {
        mode = WS2812_MODE_RAINBOW;
    }
    if (s_led_mutex != NULL) {
        xSemaphoreTake(s_led_mutex, portMAX_DELAY);
        s_mode = mode;
        xSemaphoreGive(s_led_mutex);
    } else {
        s_mode = mode;
    }
}

void ws2812_set_brightness(uint8_t brightness)
{
    if (brightness > WS2812_MAX_LIMIT) {
        brightness = WS2812_MAX_LIMIT;
    }
    if (s_led_mutex != NULL) {
        xSemaphoreTake(s_led_mutex, portMAX_DELAY);
        s_brightness = brightness;
        xSemaphoreGive(s_led_mutex);
    } else {
        s_brightness = brightness;
    }
}

void ws2812_set_hint(ws2812_hint_t hint, uint32_t duration_ms)
{
    if (s_led_mutex == NULL) {
        return;
    }
    xSemaphoreTake(s_led_mutex, portMAX_DELAY);
    s_hint = hint;
    if (hint == WS2812_HINT_NONE || duration_ms == 0) {
        s_hint_until_ms = 0;
    } else {
        s_hint_until_ms = (esp_timer_get_time() / 1000) + (int64_t)duration_ms;
    }
    xSemaphoreGive(s_led_mutex);
}

const char *ws2812_mode_short_name(ws2812_mode_t mode)
{
    switch (mode) {
        case WS2812_MODE_RAINBOW:     return "RBO";
        case WS2812_MODE_BREATH_WARM: return "WRM";
        case WS2812_MODE_TEMP_LINK:   return "TMP";
        case WS2812_MODE_AURORA:      return "AUR";
        case WS2812_MODE_STATIC_CYAN: return "CYN";
        case WS2812_MODE_OFF:         return "OFF";
        default:                      return "LED";
    }
}

void ws2812_test(void)
{
    uint16_t head = 0;
    while (1) {
        ESP_ERROR_CHECK(led_strip_clear(s_strip));
        for (uint8_t i = 0; i < WS2812_LED_NUM; i++) {
            uint8_t index = (uint8_t)((head + i) % WS2812_LED_NUM);
            float fade = 1.0f - (float)i / WS2812_LED_NUM;
            uint8_t brightness = (uint8_t)(WS2812_MAX_LIMIT * fade);
            ESP_ERROR_CHECK(led_strip_set_pixel(s_strip, index, brightness, 0, 0));
        }
        ESP_ERROR_CHECK(led_strip_refresh(s_strip));
        head = (uint16_t)((head + 1) % WS2812_LED_NUM);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
