#include "pixel_screen.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/spi_master.h"
#include "esp_err.h"
#include "max7219.h"

#define MAX7219_CASCADE_SIZE        2

#define MAX7219_SPI_HOST            SPI2_HOST
#define MAX7219_SPI_SCK             GPIO_NUM_2
#define MAX7219_SPI_MOSI            GPIO_NUM_3
#define MAX7219_SPI_CS              GPIO_NUM_4
#define MAX7219_SPI_FREQ            10000

static max7219_t pixel;

void pixel_init(void)
{
    spi_bus_config_t buscfg = {
        .mosi_io_num = MAX7219_SPI_MOSI,
        .miso_io_num = GPIO_NUM_NC,
        .sclk_io_num = MAX7219_SPI_SCK,
        .quadwp_io_num = GPIO_NUM_NC,
        .quadhd_io_num = GPIO_NUM_NC,
        .max_transfer_sz = 0,
        .flags = 0
    };

    ESP_ERROR_CHECK(spi_bus_initialize(
        MAX7219_SPI_HOST,
        &buscfg,
        SPI_DMA_CH_AUTO
    ));

    ESP_ERROR_CHECK(max7219_init_desc(
        &pixel,
        MAX7219_SPI_HOST,
        MAX7219_SPI_FREQ,
        MAX7219_SPI_CS
    ));

    pixel.cascade_size = MAX7219_CASCADE_SIZE;
    pixel.digits = pixel.cascade_size * 8;
    pixel.mirrored = false;

    ESP_ERROR_CHECK(max7219_init(&pixel));
    ESP_ERROR_CHECK(max7219_set_brightness(&pixel, 5));

}

void pixel_test()
{
    static const uint8_t arrow_up_left[8] = {
        0b00000001,
        0b00000000,
        0b00000000,
        0b00000000,
        0b10000000,
        0b11000000,
        0b11100000,
        0b11110000,
    };

    for (uint8_t i = 0; i < pixel.cascade_size; i++)
    {
        max7219_draw_image_8x8(&pixel, i * 8, arrow_up_left);
    }
    
}
