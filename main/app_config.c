/**
 * @file app_config.c
 * @brief 应用配置 NVS 持久化实现
 */

#include "app_config.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

static const char *TAG = "app_cfg";

#define NVS_NAMESPACE   "pixel_clk"
#define KEY_WIFI_SSID   "wifi_ssid"
#define KEY_WIFI_PASS   "wifi_pass"
#define KEY_SCR_BRI     "scr_bri"
#define KEY_LED_MODE    "led_mode"
#define KEY_LED_BRI     "led_bri"
#define KEY_VIEW_MODE   "view_mode"
#define KEY_HOUR_24     "hour_24"

static app_config_t s_cfg;
static SemaphoreHandle_t s_cfg_mutex = NULL;

/**
 * @brief 使用编译期默认参数填充配置结构体
 */
static void load_defaults(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    strncpy(cfg->wifi_ssid, CONFIG_PIXEL_CLOCK_WIFI_SSID, sizeof(cfg->wifi_ssid) - 1);
    strncpy(cfg->wifi_pass, CONFIG_PIXEL_CLOCK_WIFI_PASSWORD, sizeof(cfg->wifi_pass) - 1);
    cfg->screen_brightness = 5;
    cfg->led_mode          = WS2812_MODE_RAINBOW;
    cfg->led_brightness    = 40;
    cfg->view_mode         = CLOCK_VIEW_TIME_ENV;
    cfg->hour_24           = true;
}

/**
 * @brief 对配置字段进行合法范围裁剪，防止异常 NVS 数据导致越界
 */
static void sanitize_config(app_config_t *cfg)
{
    cfg->wifi_ssid[sizeof(cfg->wifi_ssid) - 1] = '\0';
    cfg->wifi_pass[sizeof(cfg->wifi_pass) - 1] = '\0';

    if (cfg->screen_brightness > 15) {
        cfg->screen_brightness = 15;
    }
    if (cfg->led_mode >= WS2812_MODE_COUNT) {
        cfg->led_mode = WS2812_MODE_RAINBOW;
    }
    if (cfg->led_brightness > 120) {
        cfg->led_brightness = 120;
    }
    if (cfg->view_mode >= CLOCK_VIEW_COUNT) {
        cfg->view_mode = CLOCK_VIEW_TIME_ENV;
    }
}

esp_err_t app_config_init(void)
{
    /* 初始化 NVS Flash 分区；若版本不兼容或无空闲页则自动擦除重建 */
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS 分区需要重新初始化，正在擦除重建...");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init 失败: %s", esp_err_to_name(err));
        return err;
    }

    if (s_cfg_mutex == NULL) {
        s_cfg_mutex = xSemaphoreCreateMutex();
        if (s_cfg_mutex == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    load_defaults(&s_cfg);

    nvs_handle_t handle;
    err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_OK) {
        size_t len = sizeof(s_cfg.wifi_ssid);
        if (nvs_get_str(handle, KEY_WIFI_SSID, s_cfg.wifi_ssid, &len) != ESP_OK) {
            strncpy(s_cfg.wifi_ssid, CONFIG_PIXEL_CLOCK_WIFI_SSID, sizeof(s_cfg.wifi_ssid) - 1);
        }

        len = sizeof(s_cfg.wifi_pass);
        if (nvs_get_str(handle, KEY_WIFI_PASS, s_cfg.wifi_pass, &len) != ESP_OK) {
            strncpy(s_cfg.wifi_pass, CONFIG_PIXEL_CLOCK_WIFI_PASSWORD, sizeof(s_cfg.wifi_pass) - 1);
        }

        uint8_t val = 0;
        if (nvs_get_u8(handle, KEY_SCR_BRI, &val) == ESP_OK) {
            s_cfg.screen_brightness = val;
        }
        if (nvs_get_u8(handle, KEY_LED_MODE, &val) == ESP_OK) {
            s_cfg.led_mode = val;
        }
        if (nvs_get_u8(handle, KEY_LED_BRI, &val) == ESP_OK) {
            s_cfg.led_brightness = val;
        }
        if (nvs_get_u8(handle, KEY_VIEW_MODE, &val) == ESP_OK) {
            s_cfg.view_mode = val;
        }
        if (nvs_get_u8(handle, KEY_HOUR_24, &val) == ESP_OK) {
            s_cfg.hour_24 = (val != 0);
        }
        nvs_close(handle);
        ESP_LOGI(TAG, "已从 NVS 加载配置 (view=%u, scr_bri=%u, led_mode=%u, led_bri=%u)",
                 s_cfg.view_mode, s_cfg.screen_brightness,
                 s_cfg.led_mode, s_cfg.led_brightness);
    } else if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "首次启动，使用默认配置");
    } else {
        ESP_LOGW(TAG, "打开 NVS 失败 (%s)，回退默认配置", esp_err_to_name(err));
    }

    sanitize_config(&s_cfg);
    return ESP_OK;
}

void app_config_get(app_config_t *out)
{
    if (out == NULL) {
        return;
    }
    if (s_cfg_mutex != NULL) {
        xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
        *out = s_cfg;
        xSemaphoreGive(s_cfg_mutex);
    } else {
        *out = s_cfg;
    }
}

esp_err_t app_config_save(const app_config_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    app_config_t clean = *cfg;
    sanitize_config(&clean);

    if (s_cfg_mutex != NULL) {
        xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    }

    s_cfg = clean;

    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        nvs_set_str(handle, KEY_WIFI_SSID, s_cfg.wifi_ssid);
        nvs_set_str(handle, KEY_WIFI_PASS, s_cfg.wifi_pass);
        nvs_set_u8(handle, KEY_SCR_BRI, s_cfg.screen_brightness);
        nvs_set_u8(handle, KEY_LED_MODE, s_cfg.led_mode);
        nvs_set_u8(handle, KEY_LED_BRI, s_cfg.led_brightness);
        nvs_set_u8(handle, KEY_VIEW_MODE, s_cfg.view_mode);
        nvs_set_u8(handle, KEY_HOUR_24, s_cfg.hour_24 ? 1 : 0);
        err = nvs_commit(handle);
        nvs_close(handle);
    }

    if (s_cfg_mutex != NULL) {
        xSemaphoreGive(s_cfg_mutex);
    }

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "保存配置到 NVS 失败: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t app_config_set_wifi(const char *ssid, const char *pass)
{
    if (ssid == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    app_config_t cfg;
    app_config_get(&cfg);
    memset(cfg.wifi_ssid, 0, sizeof(cfg.wifi_ssid));
    memset(cfg.wifi_pass, 0, sizeof(cfg.wifi_pass));
    strncpy(cfg.wifi_ssid, ssid, sizeof(cfg.wifi_ssid) - 1);
    if (pass != NULL) {
        strncpy(cfg.wifi_pass, pass, sizeof(cfg.wifi_pass) - 1);
    }
    return app_config_save(&cfg);
}
