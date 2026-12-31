/**
 * @file aht_sensor.c
 * @brief AHT20 温湿度传感器驱动、错误自恢复与缓存实现
 */

#include "aht_sensor.h"

#include <stdio.h>
#include <string.h>
#include <i2cdev.h>
#include <aht.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "hardware_cfg.h"

static const char *TAG = "aht";

static aht_t s_aht_dev;
static bool s_aht_ready = false;
static uint8_t s_fail_streak = 0;
static aht_data_t s_cached = { 0 };
static SemaphoreHandle_t s_cache_mutex = NULL;

void aht_sensor_init(void)
{
    if (s_cache_mutex == NULL) {
        s_cache_mutex = xSemaphoreCreateMutex();
    }

    esp_err_t err = i2cdev_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "i2cdev_init 失败: %s", esp_err_to_name(err));
        return;
    }

    memset(&s_aht_dev, 0, sizeof(s_aht_dev));
    s_aht_dev.type = AHT_TYPE_AHT20;

    err = aht_init_desc(
        &s_aht_dev,
        AHT_I2C_ADDRESS_GND,
        I2C_BUS_PORT,
        I2C_BUS_SDA,
        I2C_BUS_SCL
    );
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "aht_init_desc 失败: %s", esp_err_to_name(err));
        return;
    }

    err = aht_init(&s_aht_dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "AHT20 初始化失败 (%s)，后续采样时将自动重试", esp_err_to_name(err));
        s_aht_ready = false;
        return;
    }

    s_aht_ready = true;
    ESP_LOGI(TAG, "AHT20 初始化成功");

    /* 上电立即做一次初始采样，避免 UI 首个周期显示空白 */
    (void)aht_sensor_update();
}

esp_err_t aht_sensor_update(void)
{
    if (!s_aht_ready) {
        /* 尝试重新初始化尚未就绪的传感器 */
        if (aht_init(&s_aht_dev) != ESP_OK) {
            return ESP_ERR_INVALID_STATE;
        }
        s_aht_ready = true;
        s_fail_streak = 0;
    }

    float temp = 0.0f;
    float humi = 0.0f;
    esp_err_t err = aht_get_data(&s_aht_dev, &temp, &humi);
    if (err != ESP_OK) {
        s_fail_streak++;
        ESP_LOGW(TAG, "读取 AHT20 失败 (%s, 连续失败 %u 次)",
                 esp_err_to_name(err), s_fail_streak);
        if (s_fail_streak >= 3) {
            ESP_LOGW(TAG, "尝试软复位 AHT20...");
            (void)aht_reset(&s_aht_dev);
            s_fail_streak = 0;
        }
        return err;
    }

    /* 物理合理性校验（AHT20 量程：-40~85°C，0~100%RH） */
    if (temp < -40.0f || temp > 85.0f || humi < 0.0f || humi > 100.0f) {
        ESP_LOGW(TAG, "AHT20 采样值异常: T=%.2f H=%.2f", temp, humi);
        return ESP_ERR_INVALID_RESPONSE;
    }

    s_fail_streak = 0;

    if (s_cache_mutex != NULL) {
        xSemaphoreTake(s_cache_mutex, portMAX_DELAY);
    }
    s_cached.temperature = temp;
    s_cached.humidity    = humi;
    s_cached.valid       = true;
    s_cached.updated_ms  = esp_timer_get_time() / 1000;
    if (s_cache_mutex != NULL) {
        xSemaphoreGive(s_cache_mutex);
    }

    return ESP_OK;
}

void aht_sensor_get_cached(aht_data_t *out)
{
    if (out == NULL) {
        return;
    }
    if (s_cache_mutex != NULL) {
        xSemaphoreTake(s_cache_mutex, portMAX_DELAY);
        *out = s_cached;
        xSemaphoreGive(s_cache_mutex);
    } else {
        *out = s_cached;
    }
}

void aht_sensor_read(float *temp, float *humi)
{
    if (temp == NULL || humi == NULL) {
        return;
    }
    if (aht_sensor_update() == ESP_OK) {
        aht_data_t data;
        aht_sensor_get_cached(&data);
        *temp = data.temperature;
        *humi = data.humidity;
    }
}

void aht_sensor_test(void)
{
    float temp = 0.0f;
    float humi = 0.0f;
    aht_sensor_read(&temp, &humi);
    printf("Temp:%.2fC Humi:%.2f%%\n", temp, humi);
}
