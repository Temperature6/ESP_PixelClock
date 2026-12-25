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


void app_main(void)
{
    printf("Hello Pixel Clock\n");

    pixel_init();
    pixel_test();


    while (1)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    
}
