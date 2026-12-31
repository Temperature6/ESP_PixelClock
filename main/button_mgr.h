/**
 * @file button_mgr.h
 * @brief 3 路独立按键消抖与短按/长按事件管理模块
 *
 * 按键功能约定：
 * - BTN_ID_1 (GPIO18)：短按切换点阵显示视图，长按切换 12/24 小时制
 * - BTN_ID_2 (GPIO10)：短按切换氛围灯模式，长按调节氛围灯亮度
 * - BTN_ID_3 (GPIO8) ：短按调节屏幕亮度，长按开关 SoftAP 配网热点
 */

#ifndef BUTTON_MGR_H_
#define BUTTON_MGR_H_

#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief 按键逻辑编号
 */
typedef enum {
    BTN_ID_1 = 0,
    BTN_ID_2 = 1,
    BTN_ID_3 = 2,
    BTN_ID_COUNT
} button_id_t;

/**
 * @brief 按键触发事件类型
 */
typedef enum {
    BTN_EVENT_SHORT_PRESS = 0,  /*!< 短按（松手触发） */
    BTN_EVENT_LONG_PRESS,       /*!< 长按（持续按住 >= 1.5 秒触发一次） */
} button_event_type_t;

/**
 * @brief 按键事件消息结构体
 */
typedef struct {
    button_id_t id;
    button_event_type_t type;
} button_event_t;

/**
 * @brief 初始化按键 GPIO 并启动后台消抖扫描任务
 *
 * @return ESP_OK 表示初始化成功
 */
esp_err_t button_mgr_init(void);

/**
 * @brief 从事件队列获取一条按键事件
 *
 * @param[out] evt      输出按键事件
 * @param[in]  wait_ms  等待超时时间（毫秒，0 表示非阻塞）
 * @return true 表示成功读取到事件，false 表示超时无事件
 */
bool button_mgr_poll_event(button_event_t *evt, uint32_t wait_ms);

#ifdef __cplusplus
}
#endif

#endif /* BUTTON_MGR_H_ */
