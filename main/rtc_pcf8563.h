/**
 * @file rtc_pcf8563.h
 * @brief PCF8563T 实时时钟 (RTC) I2C 驱动接口
 *
 * 与 AHT20 共用 i2cdev 管理的 I2C0 总线（自动线程互斥），提供：
 * - 芯片初始化与低电压失效标志 (VL) 检测
 * - BCD 时间读写（以本地时区时间存储）
 * - 开机从 RTC 恢复系统时间、NTP 校时后回写 RTC
 */

#ifndef RTC_PCF8563_H_
#define RTC_PCF8563_H_

#include <stdbool.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 初始化 PCF8563T 设备描述符并配置控制寄存器
 *
 * @note 需先调用 i2cdev_init()；若未检测到硬件芯片，仅记录告警而不导致系统复位。
 * @return ESP_OK 表示初始化成功且芯片响应正常
 */
esp_err_t rtc_pcf8563_init(void);

/**
 * @brief 查询 PCF8563T 是否已就绪
 *
 * @return true 表示芯片在线且初始化成功
 */
bool rtc_pcf8563_is_ready(void);

/**
 * @brief 从 PCF8563T 读取当前日期时间
 *
 * @param[out] timeinfo 读取到的本地时间结构体
 * @param[out] valid    可选输出：若 VL 标志为 0 且日期字段合法则为 true；
 *                      若电池掉电导致时间不可信则为 false
 * @return ESP_OK 表示 I2C 读取成功
 */
esp_err_t rtc_pcf8563_get_time(struct tm *timeinfo, bool *valid);

/**
 * @brief 向 PCF8563T 写入日期时间（同时清除 VL 低压标志）
 *
 * @param[in] timeinfo 待写入的本地时间（年份范围 2000~2099）
 * @return ESP_OK 表示写入成功
 */
esp_err_t rtc_pcf8563_set_time(const struct tm *timeinfo);

/**
 * @brief 开机时将 PCF8563T 中的有效时间同步至 ESP32 系统时钟
 *
 * @note 调用前应先配置好 TZ 环境变量（如 CST-8）。
 * @return ESP_OK 表示 RTC 时间有效并已写入系统时钟；否则返回错误码
 */
esp_err_t rtc_pcf8563_sync_to_system(void);

/**
 * @brief 将当前 ESP32 系统时间回写至 PCF8563T（常用于 NTP 校时成功后）
 *
 * @return ESP_OK 表示回写成功
 */
esp_err_t rtc_pcf8563_sync_from_system(void);

#ifdef __cplusplus
}
#endif

#endif /* RTC_PCF8563_H_ */
