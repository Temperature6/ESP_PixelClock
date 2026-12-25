#include "ws2812.h"
#include <led_strip.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define WS2812_GPIO         GPIO_NUM_19
#define WS2812_LED_NUM      16
#define WS2812_RMT_RES_HZ   (10 * 1000 * 1000)

static led_strip_handle_t strip;

void ws2812_init(void)
{
    led_strip_config_t strip_config = {
        .strip_gpio_num = WS2812_GPIO,
        .max_leds = WS2812_LED_NUM,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
        .flags = {
            .invert_out = false,
        },
    };

    led_strip_rmt_config_t rmt_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = WS2812_RMT_RES_HZ,
        .mem_block_symbols = 64,
        .flags = {
            .with_dma = false,
        },
    };

    ESP_ERROR_CHECK(led_strip_new_rmt_device(
        &strip_config,
        &rmt_config,
        &strip
    ));

    ESP_ERROR_CHECK(led_strip_clear(strip));
}

void ws2812_test(void)
{
#define WS2812_MAX_BRIGHT   120
    uint16_t head = 0;

    while (1) {
        ESP_ERROR_CHECK(led_strip_clear(strip));

        for (uint8_t i = 0; i < WS2812_LED_NUM; i++) {
            uint8_t index = (head + i) % WS2812_LED_NUM;

            // i = 0 最亮，后面逐渐变暗
            float fade = 1.0f - (float)i / WS2812_LED_NUM;
            uint8_t brightness = (uint8_t)(WS2812_MAX_BRIGHT * fade);

            ESP_ERROR_CHECK(led_strip_set_pixel(
                strip,
                index,
                brightness,
                0,
                0
            ));
        }

        ESP_ERROR_CHECK(led_strip_refresh(strip));

        head = (head + 1) % WS2812_LED_NUM;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
