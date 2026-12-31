/**
 * @file pixel_screen.c
 * @brief 32x16 点阵屏虚拟帧缓冲、级联坐标映射与 MAX7219 硬件刷新实现
 *
 * 物理映射说明：
 * 1. MAX7219 原理图中 DIG0~DIG7 对应单块 8x8 点阵的 ROW1~ROW8（y=0..7）；
 *    SEGDP, SEGA~SEGG 对应 COL1~COL8（bit7=最左列 x=0 .. bit0=最右列 x=7）。
 * 2. esp-idf-lib/max7219 中 chip=0 对应级联链最末端的芯片（U17，第 8 块），
 *    chip=(cascade_size-1) 对应最靠近单片机 DIN 的芯片（U2，第 1 块）。
 * 3. 本模块通过 s_panel_map 将物理级联序号 (0..7) 映射到逻辑 4x2 网格，
 *    便于快速适配不同的 PCB 走线与模块方向。
 */

#include "pixel_screen.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "hardware_cfg.h"
#include "pixel_font.h"

static const char *TAG = "pixel_screen";

typedef struct {
    uint8_t grid_x;     /*!< 逻辑横向块坐标 (0..3，从左到右) */
    uint8_t grid_y;     /*!< 逻辑纵向块坐标 (0..1，0=上排，1=下排) */
    uint16_t rot_deg;   /*!< 该块额外顺时针旋转角度 (0 / 90 / 180 / 270) */
} panel_map_entry_t;

/**
 * @brief 物理级联顺序 chain_idx (0=U2 第1块 .. 7=U17 第8块) 到 4x2 逻辑网格的映射表
 */
static const panel_map_entry_t s_panel_map[MAX7219_CASCADE_SIZE] = {
#if PIXEL_SCREEN_LAYOUT == PIXEL_LAYOUT_SERPENTINE
    /* 上排左->右 (U1, U3, U5, U8)，下排右->左且旋转 180° (U10, U12, U14, U16) */
    { 0, 0, PIXEL_MODULE_ROTATION_DEG },
    { 1, 0, PIXEL_MODULE_ROTATION_DEG },
    { 2, 0, PIXEL_MODULE_ROTATION_DEG },
    { 3, 0, PIXEL_MODULE_ROTATION_DEG },
    { 3, 1, (PIXEL_MODULE_ROTATION_DEG + 180) % 360 },
    { 2, 1, (PIXEL_MODULE_ROTATION_DEG + 180) % 360 },
    { 1, 1, (PIXEL_MODULE_ROTATION_DEG + 180) % 360 },
    { 0, 1, (PIXEL_MODULE_ROTATION_DEG + 180) % 360 },
#elif PIXEL_SCREEN_LAYOUT == PIXEL_LAYOUT_Z_ORDER_BOTTOM_UP
    /* 下排左->右先级联，上排左->右后级联 */
    { 0, 1, PIXEL_MODULE_ROTATION_DEG },
    { 1, 1, PIXEL_MODULE_ROTATION_DEG },
    { 2, 1, PIXEL_MODULE_ROTATION_DEG },
    { 3, 1, PIXEL_MODULE_ROTATION_DEG },
    { 0, 0, PIXEL_MODULE_ROTATION_DEG },
    { 1, 0, PIXEL_MODULE_ROTATION_DEG },
    { 2, 0, PIXEL_MODULE_ROTATION_DEG },
    { 3, 0, PIXEL_MODULE_ROTATION_DEG },
#else
    /* 默认 Z 字形：上排左->右 (第1~4块)，下排左->右 (第5~8块) */
    { 0, 0, PIXEL_MODULE_ROTATION_DEG },
    { 1, 0, PIXEL_MODULE_ROTATION_DEG },
    { 2, 0, PIXEL_MODULE_ROTATION_DEG },
    { 3, 0, PIXEL_MODULE_ROTATION_DEG },
    { 0, 1, PIXEL_MODULE_ROTATION_DEG },
    { 1, 1, PIXEL_MODULE_ROTATION_DEG },
    { 2, 1, PIXEL_MODULE_ROTATION_DEG },
    { 3, 1, PIXEL_MODULE_ROTATION_DEG },
#endif
};

static max7219_t s_pixel_dev;
static bool s_screen_ready = false;
static SemaphoreHandle_t s_screen_mutex = NULL;

/* 32x16 逻辑帧缓冲：s_fb[y] 的 bit31 表示 x=0，bit0 表示 x=31 */
static uint32_t s_fb[PIXEL_SCREEN_HEIGHT];

/* 上一次已刷入硬件的 8 块 8x8 缓存，用于脏块检测以减少冗余 SPI 通信 */
static uint8_t s_hw_cache[MAX7219_CASCADE_SIZE][8];
static bool s_hw_cache_valid = false;

void pixel_init(void)
{
    if (s_screen_mutex == NULL) {
        s_screen_mutex = xSemaphoreCreateMutex();
    }

    spi_bus_config_t buscfg = {
        .mosi_io_num     = MAX7219_SPI_MOSI,
        .miso_io_num     = GPIO_NUM_NC,
        .sclk_io_num     = MAX7219_SPI_SCK,
        .quadwp_io_num   = GPIO_NUM_NC,
        .quadhd_io_num   = GPIO_NUM_NC,
        .max_transfer_sz = 0,
        .flags           = 0,
    };

    ESP_ERROR_CHECK(spi_bus_initialize(
        MAX7219_SPI_HOST,
        &buscfg,
        SPI_DMA_CH_AUTO
    ));

    memset(&s_pixel_dev, 0, sizeof(s_pixel_dev));
    ESP_ERROR_CHECK(max7219_init_desc(
        &s_pixel_dev,
        MAX7219_SPI_HOST,
        MAX7219_SPI_FREQ,
        MAX7219_SPI_CS
    ));

    s_pixel_dev.cascade_size = MAX7219_CASCADE_SIZE;
    s_pixel_dev.digits       = MAX7219_CASCADE_SIZE * 8;
    s_pixel_dev.mirrored     = false;

    ESP_ERROR_CHECK(max7219_init(&s_pixel_dev));
    ESP_ERROR_CHECK(max7219_set_brightness(&s_pixel_dev, 5));

    memset(s_fb, 0, sizeof(s_fb));
    memset(s_hw_cache, 0, sizeof(s_hw_cache));
    s_hw_cache_valid = false;
    s_screen_ready   = true;

    ESP_LOGI(TAG, "32x16 MAX7219 点阵屏初始化完成 (cascade=%d, freq=%dHz)",
             MAX7219_CASCADE_SIZE, MAX7219_SPI_FREQ);
}

void pixel_screen_set_brightness(uint8_t brightness)
{
    if (!s_screen_ready) {
        return;
    }
    if (brightness > MAX7219_MAX_BRIGHTNESS) {
        brightness = MAX7219_MAX_BRIGHTNESS;
    }
    if (s_screen_mutex != NULL) {
        xSemaphoreTake(s_screen_mutex, portMAX_DELAY);
    }
    esp_err_t err = max7219_set_brightness(&s_pixel_dev, brightness);
    if (s_screen_mutex != NULL) {
        xSemaphoreGive(s_screen_mutex);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "设置点阵亮度失败: %s", esp_err_to_name(err));
    }
}

void pixel_screen_clear(void)
{
    memset(s_fb, 0, sizeof(s_fb));
}

void pixel_screen_set_pixel(int x, int y, bool on)
{
    if (x < 0 || x >= PIXEL_SCREEN_WIDTH || y < 0 || y >= PIXEL_SCREEN_HEIGHT) {
        return;
    }
    uint32_t mask = (1UL << (PIXEL_SCREEN_WIDTH - 1 - x));
    if (on) {
        s_fb[y] |= mask;
    } else {
        s_fb[y] &= ~mask;
    }
}

void pixel_screen_draw_hline(int x, int y, int len, bool on)
{
    for (int i = 0; i < len; i++) {
        pixel_screen_set_pixel(x + i, y, on);
    }
}

void pixel_screen_fill_rect(int x, int y, int w, int h, bool on)
{
    for (int dy = 0; dy < h; dy++) {
        for (int dx = 0; dx < w; dx++) {
            pixel_screen_set_pixel(x + dx, y + dy, on);
        }
    }
}

void pixel_screen_draw_bitmap(int x, int y, int w, int h, const uint8_t *rows)
{
    if (rows == NULL || w <= 0 || h <= 0) {
        return;
    }
    for (int row = 0; row < h; row++) {
        uint8_t bits = rows[row];
        for (int col = 0; col < w; col++) {
            if (bits & (1U << (w - 1 - col))) {
                pixel_screen_set_pixel(x + col, y + row, true);
            }
        }
    }
}

int pixel_screen_draw_str_3x5(int x, int y, const char *str)
{
    if (str == NULL) {
        return x;
    }
    int cur_x = x;
    for (const char *p = str; *p != '\0'; p++) {
        pixel_glyph_t g = pixel_font_get_3x5(*p);
        pixel_screen_draw_bitmap(cur_x, y, g.width, g.height, g.rows);
        cur_x += g.width + 1;
    }
    return cur_x;
}

int pixel_screen_draw_str_5x7(int x, int y, const char *str)
{
    if (str == NULL) {
        return x;
    }
    int cur_x = x;
    for (const char *p = str; *p != '\0'; p++) {
        pixel_glyph_t g = pixel_font_get_5x7(*p);
        pixel_screen_draw_bitmap(cur_x, y, g.width, g.height, g.rows);
        cur_x += g.width + 1;
    }
    return cur_x;
}

void pixel_screen_draw_digit_6x11(int x, int y, char digit)
{
    pixel_glyph_t g = pixel_font_get_digit_6x11(digit);
    pixel_screen_draw_bitmap(x, y, g.width, g.height, g.rows);
}

/**
 * @brief 从 32x16 逻辑帧缓冲中提取并旋转单个 8x8 模块的硬件位图
 */
static void extract_block(const panel_map_entry_t *map, uint8_t out_block[8])
{
    memset(out_block, 0, 8);
    int base_x = map->grid_x * 8;
    int base_y = map->grid_y * 8;

    for (int ly = 0; ly < 8; ly++) {
        uint32_t row_bits = s_fb[base_y + ly];
        for (int lx = 0; lx < 8; lx++) {
            uint32_t mask = (1UL << (PIXEL_SCREEN_WIDTH - 1 - (base_x + lx)));
            if ((row_bits & mask) == 0) {
                continue;
            }
            int rx = lx;
            int ry = ly;
            switch (map->rot_deg) {
                case 90:
                    rx = 7 - ly;
                    ry = lx;
                    break;
                case 180:
                    rx = 7 - lx;
                    ry = 7 - ly;
                    break;
                case 270:
                    rx = ly;
                    ry = 7 - lx;
                    break;
                default:
                    break;
            }
            out_block[ry] |= (uint8_t)(0x80U >> rx);
        }
    }
}

esp_err_t pixel_screen_flush(bool force_all)
{
    if (!s_screen_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_screen_mutex != NULL) {
        xSemaphoreTake(s_screen_mutex, portMAX_DELAY);
    }

    esp_err_t err = ESP_OK;
    for (uint8_t chain_idx = 0; chain_idx < MAX7219_CASCADE_SIZE; chain_idx++) {
        uint8_t block[8];
        extract_block(&s_panel_map[chain_idx], block);

        if (!force_all && s_hw_cache_valid &&
            memcmp(block, s_hw_cache[chain_idx], sizeof(block)) == 0) {
            continue;
        }

        /*
         * esp-idf-lib/max7219 驱动中 buf[0] 最先移入级联链并最终停留在末端芯片 (第 8 块)，
         * 因此物理级联顺序 chain_idx (0=第1块 .. 7=第8块) 对应的驱动芯片索引为 (7 - chain_idx)。
         */
        uint8_t chip_idx = (uint8_t)((MAX7219_CASCADE_SIZE - 1) - chain_idx);
        err = max7219_draw_image_8x8(&s_pixel_dev, (uint8_t)(chip_idx * 8), block);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "刷新第 %u 块点阵失败: %s", chain_idx + 1, esp_err_to_name(err));
            break;
        }
        memcpy(s_hw_cache[chain_idx], block, sizeof(block));
    }

    if (err == ESP_OK) {
        s_hw_cache_valid = true;
    }

    if (s_screen_mutex != NULL) {
        xSemaphoreGive(s_screen_mutex);
    }
    return err;
}

void pixel_test(void)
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

    for (uint8_t i = 0; i < s_pixel_dev.cascade_size; i++) {
        max7219_draw_image_8x8(&s_pixel_dev, (uint8_t)(i * 8), arrow_up_left);
    }
}
