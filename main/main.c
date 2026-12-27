/*
 * SPDX-FileCopyrightText: 2010-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: CC0-1.0
 */

#include <stdio.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "pixel_screen.h"
#include "ws2812.h"
#include "aht_sensor.h"


void app_main(void)
{
    printf("Hello Pixel Clock\n");

    //硬件初始化
    aht_sensor_init();
    pixel_init();
    ws2812_init();

    //硬件测试
    aht_sensor_test();
    pixel_test();
    ws2812_test();


    while (1)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    
}
