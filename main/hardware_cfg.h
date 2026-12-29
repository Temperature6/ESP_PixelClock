#ifndef HARDWARE_CFG_H_
#define HARDWARE_CFG_H_

/* 
* MAX7219 点阵配置
*/
#define MAX7219_CASCADE_SIZE        2
#define MAX7219_SPI_HOST            SPI2_HOST
#define MAX7219_SPI_SCK             GPIO_NUM_2
#define MAX7219_SPI_MOSI            GPIO_NUM_3
#define MAX7219_SPI_CS              GPIO_NUM_7
#define MAX7219_SPI_FREQ            10000

/* 
* WS2812 彩灯配置
*/
#define WS2812_GPIO         GPIO_NUM_19
#define WS2812_LED_NUM      16
#define WS2812_RMT_RES_HZ   (10 * 1000 * 1000)

/* 
* I2C 总线配置
*/
#define I2C_BUS_PORT        I2C_NUM_0
#define I2C_BUS_SDA         GPIO_NUM_4
#define I2C_BUS_SCL         GPIO_NUM_5

/* 
* 按键 GPIO 配置
*/
#define BTN_1_GPIO          GPIO_NUM_18
#define BTN_2_GPIO          GPIO_NUM_10
#define BTN_3_GPIO          GPIO_NUM_8


#endif //HARDWARE_CFG_H_
