/**
 * @file button_mgr.c
 * @brief 3 路独立按键软件消抖与短按/长按状态机实现
 */

#include "button_mgr.h"

#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "hardware_cfg.h"

static const char *TAG = "button_mgr";

#define BTN_SCAN_PERIOD_MS      20      /*!< 按键轮询周期（ms） */
#define BTN_DEBOUNCE_TICKS      2       /*!< 消抖确认次数：2 * 20ms = 40ms */
#define BTN_LONG_PRESS_TICKS    75      /*!< 长按判定阈值：75 * 20ms = 1500ms */
#define BTN_QUEUE_LEN           16

typedef struct {
    gpio_num_t gpio;
    uint16_t pressed_ticks;
    bool stable_pressed;
    bool long_fired;
} btn_state_t;

static btn_state_t s_btns[BTN_ID_COUNT] = {
    [BTN_ID_1] = { .gpio = BTN_1_GPIO },
    [BTN_ID_2] = { .gpio = BTN_2_GPIO },
    [BTN_ID_3] = { .gpio = BTN_3_GPIO },
};

static QueueHandle_t s_evt_queue = NULL;

static void push_event(button_id_t id, button_event_type_t type)
{
    if (s_evt_queue == NULL) {
        return;
    }
    button_event_t evt = {
        .id   = id,
        .type = type,
    };
    if (xQueueSend(s_evt_queue, &evt, 0) != pdTRUE) {
        ESP_LOGW(TAG, "按键事件队列已满，丢弃事件 (btn=%d, type=%d)", id, type);
    }
}

static void button_scan_task(void *arg)
{
    (void)arg;
    while (1) {
        for (int i = 0; i < BTN_ID_COUNT; i++) {
            bool active = (gpio_get_level(s_btns[i].gpio) == BTN_ACTIVE_LEVEL);
            if (active) {
                if (s_btns[i].pressed_ticks < UINT16_MAX) {
                    s_btns[i].pressed_ticks++;
                }
                if (!s_btns[i].stable_pressed &&
                    s_btns[i].pressed_ticks >= BTN_DEBOUNCE_TICKS) {
                    s_btns[i].stable_pressed = true;
                }
                if (s_btns[i].stable_pressed && !s_btns[i].long_fired &&
                    s_btns[i].pressed_ticks >= BTN_LONG_PRESS_TICKS) {
                    s_btns[i].long_fired = true;
                    push_event((button_id_t)i, BTN_EVENT_LONG_PRESS);
                }
            } else {
                /* 松手时若已确认按下且未触发过长按，则派发短按事件 */
                if (s_btns[i].stable_pressed && !s_btns[i].long_fired) {
                    push_event((button_id_t)i, BTN_EVENT_SHORT_PRESS);
                }
                s_btns[i].pressed_ticks  = 0;
                s_btns[i].stable_pressed = false;
                s_btns[i].long_fired     = false;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(BTN_SCAN_PERIOD_MS));
    }
}

esp_err_t button_mgr_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BTN_1_GPIO) |
                        (1ULL << BTN_2_GPIO) |
                        (1ULL << BTN_3_GPIO),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,     /* 配合外部 10K 上拉提供冗余保护 */
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };

    esp_err_t err = gpio_config(&io_conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "按键 GPIO 初始化失败: %s", esp_err_to_name(err));
        return err;
    }

    s_evt_queue = xQueueCreate(BTN_QUEUE_LEN, sizeof(button_event_t));
    if (s_evt_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    BaseType_t ok = xTaskCreate(button_scan_task, "btn_scan", 2048, NULL, 5, NULL);
    if (ok != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "按键管理初始化完成 (BTN1=IO%d, BTN2=IO%d, BTN3=IO%d)",
             BTN_1_GPIO, BTN_2_GPIO, BTN_3_GPIO);
    return ESP_OK;
}

bool button_mgr_poll_event(button_event_t *evt, uint32_t wait_ms)
{
    if (s_evt_queue == NULL || evt == NULL) {
        return false;
    }
    return xQueueReceive(s_evt_queue, evt, pdMS_TO_TICKS(wait_ms)) == pdTRUE;
}
