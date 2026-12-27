#include "aht_sensor.h"
#include <esp_log.h>
#include <i2cdev.h>
#include <aht.h>
#include "hardware_cfg.h"

static const char *TAG = "aht";

aht_t aht_sensor;

void aht_sensor_init(void)
{
    ESP_ERROR_CHECK(i2cdev_init());

    aht_sensor.type = AHT_TYPE_AHT20;

    ESP_ERROR_CHECK(aht_init_desc(
        &aht_sensor,
        AHT_I2C_ADDRESS_GND,
        I2C_BUS_PORT,
        I2C_BUS_SDA,
        I2C_BUS_SCL
    ));

    esp_err_t err = aht_init(&aht_sensor);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "aht_init failed: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "init ok");
}

void aht_sensor_read(float *temp, float *humi)
{
    esp_err_t err = aht_get_data(&aht_sensor, temp, humi);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "read failed: %s", esp_err_to_name(err));
    }
    return;
}

void aht_sensor_test()
{
    float temp = 0.0f, humi = 0.0f;
    aht_sensor_read(&temp, &humi);
    printf("Temp:%.2fC Humi:%.2f%%\n", temp, humi);
}
