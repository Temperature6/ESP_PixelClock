/**
 * @file aht_sensor.h
 * @brief AHT20 温湿度传感器驱动与线程安全缓存封装
 */

#ifndef AHT_SENSOR_H_
#define AHT_SENSOR_H_

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief AHT20 缓存测量数据结构
 */
typedef struct {
    float temperature;      /*!< 温度（摄氏度 °C） */
    float humidity;         /*!< 相对湿度（%RH） */
    bool valid;             /*!< 是否已采集到有效数据 */
    int64_t updated_ms;     /*!< 最近一次成功采集的系统时间戳（ms） */
} aht_data_t;

/**
 * @brief 初始化 AHT20 传感器（与 PCF8563T 共用 i2cdev I2C0 总线）
 */
void aht_sensor_init(void);

/**
 * @brief 阻塞读取一次温湿度（兼容原有测试接口）
 *
 * @param[out] temp 温度指针（°C）
 * @param[out] humi 湿度指针（%RH）
 */
void aht_sensor_read(float *temp, float *humi);

/**
 * @brief 触发一次 AHT20 采集并刷新内部线程安全缓存（异常连续出现时自动软复位）
 *
 * @return ESP_OK 表示读取成功且数据在合法范围内
 */
esp_err_t aht_sensor_update(void);

/**
 * @brief 非阻塞获取最近一次缓存的温湿度数据（供 UI / 氛围灯 / Web 页面读取）
 *
 * @param[out] out 输出缓存数据结构体
 */
void aht_sensor_get_cached(aht_data_t *out);

/**
 * @brief 硬件测试打印函数（保留原有调试入口）
 */
void aht_sensor_test(void);

#ifdef __cplusplus
}
#endif

#endif /* AHT_SENSOR_H_ */
