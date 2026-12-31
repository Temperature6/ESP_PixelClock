/**
 * @file wifi_time_mgr.h
 * @brief WiFi 联网、SoftAP 网页配网控制面板与 SNTP 自动校时管理模块
 *
 * 功能概述：
 * 1. 开机优先设置时区并尝试从片外 PCF8563T RTC 恢复本地时间（无网也能正确走时）；
 * 2. 若已保存 WiFi 凭据则自动以 STA 模式连接路由器并在断线后自动重连；
 * 3. 连网后自动启动多服务器 SNTP 校时，校时成功后将精确时间回写 PCF8563T RTC；
 * 4. 无 WiFi 凭据或长按 BTN_3 时启动 SoftAP 热点 (ESP_PixelClock) 与内嵌 HTTP 网页，
 *    支持手机/电脑访问配网、远程切换显示模式/亮度/氛围灯及手动触发 NTP 校时。
 */

#ifndef WIFI_TIME_MGR_H_
#define WIFI_TIME_MGR_H_

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief WiFi 当前运行状态枚举
 */
typedef enum {
    WIFI_STATE_DISCONNECTED = 0,    /*!< 未连接路由器 */
    WIFI_STATE_CONNECTING,          /*!< 正在连接路由器 */
    WIFI_STATE_CONNECTED,           /*!< 已连接并获取到 IPv4 地址 */
    WIFI_STATE_AP_PORTAL,           /*!< SoftAP 配网/控制台模式运行中 */
} wifi_state_t;

/**
 * @brief 外部事件回调函数类型（用于通知 UI / 氛围灯立即响应）
 */
typedef void (*wifi_time_notify_cb_t)(void);

/**
 * @brief 初始化系统时区并从 PCF8563T 恢复开机时间（应在启动 WiFi 前调用）
 */
void wifi_time_init_timezone_and_rtc(void);

/**
 * @brief 注册状态变更回调（Web 改配置 / NTP 校时成功）
 *
 * @param[in] on_config_changed 当网页修改显示/灯光配置时触发
 * @param[in] on_time_synced    当 SNTP 校时完成并回写 RTC 时触发
 */
void wifi_time_set_callbacks(wifi_time_notify_cb_t on_config_changed,
                             wifi_time_notify_cb_t on_time_synced);

/**
 * @brief 初始化 WiFi 协议栈、HTTP 网页服务与 SNTP 校时服务
 *
 * @return ESP_OK 表示初始化成功
 */
esp_err_t wifi_time_mgr_init(void);

/**
 * @brief 切换 SoftAP 配网热点模式开关（供长按 BTN_3 调用）
 *
 * @param[in] enable true 开启 AP+STA 配网热点；false 关闭 AP 切回纯 STA 模式
 */
void wifi_time_set_ap_mode(bool enable);

/**
 * @brief 主动触发一次 SNTP 重新校时（仅在已联网时生效）
 */
void wifi_time_trigger_ntp_sync(void);

/**
 * @brief 获取当前 WiFi 运行状态
 */
wifi_state_t wifi_time_get_state(void);

/**
 * @brief 查询是否已完成过至少一次有效的 NTP 时间同步
 */
bool wifi_time_is_ntp_synced(void);

/**
 * @brief 查询当前是否处于 SoftAP 配网模式
 */
bool wifi_time_is_ap_active(void);

/**
 * @brief 在主循环中周期调用，安全处理延迟 RTC 回写与 NTP 通知回调
 *
 * @note 避免在 LwIP tcpip 回调线程中直接执行 I2C 写操作。
 */
void wifi_time_mgr_poll(void);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_TIME_MGR_H_ */
