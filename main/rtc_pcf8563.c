/**
 * @file rtc_pcf8563.c
 * @brief PCF8563T 实时时钟驱动实现（基于 esp-idf-lib/i2cdev）
 */

#include "rtc_pcf8563.h"

#include <string.h>
#include <sys/time.h>
#include <i2cdev.h>
#include "esp_log.h"
#include "hardware_cfg.h"

static const char *TAG = "rtc_pcf8563";

/* PCF8563T 内部寄存器地址定义 */
#define PCF8563_REG_CTRL_STATUS1    0x00    /*!< 控制/状态寄存器 1（bit5=STOP） */
#define PCF8563_REG_CTRL_STATUS2    0x01    /*!< 控制/状态寄存器 2（中断/报警控制） */
#define PCF8563_REG_VL_SECONDS      0x02    /*!< 秒寄存器（bit7=VL 低压标志） */
#define PCF8563_REG_CLKOUT_CTRL     0x0D    /*!< CLKOUT 频率控制寄存器 */

#define PCF8563_VL_FLAG             0x80    /*!< VL=1 表示振荡器曾停振，时间无效 */

static i2c_dev_t s_rtc_dev;
static bool s_rtc_ready = false;

static inline uint8_t bcd_to_dec(uint8_t bcd)
{
    return (uint8_t)(((bcd >> 4) * 10) + (bcd & 0x0F));
}

static inline uint8_t dec_to_bcd(uint8_t dec)
{
    return (uint8_t)(((dec / 10) << 4) | (dec % 10));
}

esp_err_t rtc_pcf8563_init(void)
{
    memset(&s_rtc_dev, 0, sizeof(s_rtc_dev));
    s_rtc_dev.port                 = I2C_BUS_PORT;
    s_rtc_dev.addr                 = PCF8563_I2C_ADDR;
    s_rtc_dev.addr_bit_len         = I2C_ADDR_BIT_LEN_7;
    s_rtc_dev.cfg.sda_io_num       = I2C_BUS_SDA;
    s_rtc_dev.cfg.scl_io_num       = I2C_BUS_SCL;
    s_rtc_dev.cfg.sda_pullup_en    = false; /* 板载已有 4.7K 外部上拉电阻 */
    s_rtc_dev.cfg.scl_pullup_en    = false;
    s_rtc_dev.cfg.master.clk_speed = I2C_BUS_FREQ_HZ;

    esp_err_t err = i2c_dev_create_mutex(&s_rtc_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "创建 I2C 互斥锁失败: %s", esp_err_to_name(err));
        return err;
    }

    /* 检测总线上是否存在 PCF8563T */
    err = i2c_dev_check_present(&s_rtc_dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "未检测到 PCF8563T (0x%02X): %s，将仅使用内部时钟与 NTP",
                 PCF8563_I2C_ADDR, esp_err_to_name(err));
        s_rtc_ready = false;
        return err;
    }

    /* 清除 STOP 位与中断标志，关闭 CLKOUT 输出以降低功耗 */
    uint8_t ctrl[2] = { 0x00, 0x00 };
    uint8_t clkout  = 0x00;

    I2C_DEV_TAKE_MUTEX(&s_rtc_dev);
    err = i2c_dev_write_reg(&s_rtc_dev, PCF8563_REG_CTRL_STATUS1, ctrl, sizeof(ctrl));
    if (err == ESP_OK) {
        err = i2c_dev_write_reg(&s_rtc_dev, PCF8563_REG_CLKOUT_CTRL, &clkout, 1);
    }
    I2C_DEV_GIVE_MUTEX(&s_rtc_dev);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "初始化 PCF8563T 控制寄存器失败: %s", esp_err_to_name(err));
        s_rtc_ready = false;
        return err;
    }

    s_rtc_ready = true;
    ESP_LOGI(TAG, "PCF8563T 初始化成功 (I2C addr=0x%02X)", PCF8563_I2C_ADDR);
    return ESP_OK;
}

bool rtc_pcf8563_is_ready(void)
{
    return s_rtc_ready;
}

esp_err_t rtc_pcf8563_get_time(struct tm *timeinfo, bool *valid)
{
    if (timeinfo == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_rtc_ready) {
        if (valid != NULL) {
            *valid = false;
        }
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t raw[7] = { 0 };
    I2C_DEV_TAKE_MUTEX(&s_rtc_dev);
    esp_err_t err = i2c_dev_read_reg(&s_rtc_dev, PCF8563_REG_VL_SECONDS, raw, sizeof(raw));
    I2C_DEV_GIVE_MUTEX(&s_rtc_dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "读取 PCF8563T 时间寄存器失败: %s", esp_err_to_name(err));
        if (valid != NULL) {
            *valid = false;
        }
        return err;
    }

    bool vl_set  = (raw[0] & PCF8563_VL_FLAG) != 0;
    int sec      = bcd_to_dec(raw[0] & 0x7F);
    int min      = bcd_to_dec(raw[1] & 0x7F);
    int hour     = bcd_to_dec(raw[2] & 0x3F);
    int mday     = bcd_to_dec(raw[3] & 0x3F);
    int wday     = raw[4] & 0x07;
    int mon      = bcd_to_dec(raw[5] & 0x1F);
    int year2000 = bcd_to_dec(raw[6]); /* 00~99 对应 2000~2099 */

    memset(timeinfo, 0, sizeof(*timeinfo));
    timeinfo->tm_sec  = sec;
    timeinfo->tm_min  = min;
    timeinfo->tm_hour = hour;
    timeinfo->tm_mday = mday;
    timeinfo->tm_wday = wday;
    timeinfo->tm_mon  = (mon >= 1) ? (mon - 1) : 0;
    timeinfo->tm_year = year2000 + 100; /* struct tm 从 1900 年起算 */

    bool fields_ok = (!vl_set) &&
                     (sec >= 0 && sec <= 59) &&
                     (min >= 0 && min <= 59) &&
                     (hour >= 0 && hour <= 23) &&
                     (mday >= 1 && mday <= 31) &&
                     (mon >= 1 && mon <= 12) &&
                     (year2000 >= 24 && year2000 <= 99);

    if (valid != NULL) {
        *valid = fields_ok;
    }
    return ESP_OK;
}

esp_err_t rtc_pcf8563_set_time(const struct tm *timeinfo)
{
    if (timeinfo == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_rtc_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    int year = timeinfo->tm_year + 1900;
    if (year < 2000 || year > 2099) {
        ESP_LOGW(TAG, "年份 %d 超出 PCF8563T 支持范围 (2000~2099)", year);
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t raw[7];
    raw[0] = dec_to_bcd((uint8_t)timeinfo->tm_sec) & 0x7F; /* bit7=0 清除 VL 标志 */
    raw[1] = dec_to_bcd((uint8_t)timeinfo->tm_min) & 0x7F;
    raw[2] = dec_to_bcd((uint8_t)timeinfo->tm_hour) & 0x3F;
    raw[3] = dec_to_bcd((uint8_t)timeinfo->tm_mday) & 0x3F;
    raw[4] = (uint8_t)(timeinfo->tm_wday & 0x07);
    raw[5] = dec_to_bcd((uint8_t)(timeinfo->tm_mon + 1)) & 0x1F; /* 世纪位=0 (20xx) */
    raw[6] = dec_to_bcd((uint8_t)(year - 2000));

    I2C_DEV_TAKE_MUTEX(&s_rtc_dev);
    esp_err_t err = i2c_dev_write_reg(&s_rtc_dev, PCF8563_REG_VL_SECONDS, raw, sizeof(raw));
    I2C_DEV_GIVE_MUTEX(&s_rtc_dev);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "写入 PCF8563T 时间失败: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "已写入 PCF8563T: %04d-%02d-%02d %02d:%02d:%02d",
             year, timeinfo->tm_mon + 1, timeinfo->tm_mday,
             timeinfo->tm_hour, timeinfo->tm_min, timeinfo->tm_sec);
    return ESP_OK;
}

esp_err_t rtc_pcf8563_sync_to_system(void)
{
    struct tm tm_rtc;
    bool valid = false;
    esp_err_t err = rtc_pcf8563_get_time(&tm_rtc, &valid);
    if (err != ESP_OK) {
        return err;
    }
    if (!valid) {
        ESP_LOGW(TAG, "PCF8563T 时间无效（可能纽扣电池首次上电或掉电），等待 NTP 校时");
        return ESP_ERR_INVALID_STATE;
    }

    tm_rtc.tm_isdst = -1;
    time_t epoch = mktime(&tm_rtc);
    if (epoch < 0) {
        return ESP_FAIL;
    }

    struct timeval tv = {
        .tv_sec  = epoch,
        .tv_usec = 0,
    };
    settimeofday(&tv, NULL);
    ESP_LOGI(TAG, "已从 PCF8563T 恢复系统时间: %04d-%02d-%02d %02d:%02d:%02d",
             tm_rtc.tm_year + 1900, tm_rtc.tm_mon + 1, tm_rtc.tm_mday,
             tm_rtc.tm_hour, tm_rtc.tm_min, tm_rtc.tm_sec);
    return ESP_OK;
}

esp_err_t rtc_pcf8563_sync_from_system(void)
{
    if (!s_rtc_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    time_t now = 0;
    struct tm tm_now;
    time(&now);
    localtime_r(&now, &tm_now);

    if ((tm_now.tm_year + 1900) < 2024) {
        return ESP_ERR_INVALID_STATE;
    }
    return rtc_pcf8563_set_time(&tm_now);
}
