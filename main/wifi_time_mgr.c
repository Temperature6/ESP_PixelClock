/**
 * @file wifi_time_mgr.c
 * @brief WiFi STA/SoftAP、内嵌 Web 控制台与 SNTP 校时模块实现
 */

#include "wifi_time_mgr.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "sdkconfig.h"

#include "aht_sensor.h"
#include "app_config.h"
#include "rtc_pcf8563.h"
#include "ws2812.h"

static const char *TAG = "wifi_time";

#define WIFI_RECONNECT_DELAY_US     (5ULL * 1000ULL * 1000ULL) /*!< 断线 5 秒后自动重连 */
#define HTTP_POST_MAX_LEN           512

static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif  = NULL;
static httpd_handle_t s_httpd   = NULL;
static esp_timer_handle_t s_reconnect_timer = NULL;

static volatile wifi_state_t s_wifi_state = WIFI_STATE_DISCONNECTED;
static volatile bool s_ap_active          = false;
static volatile bool s_sntp_started       = false;
static volatile bool s_ntp_synced         = false;
static volatile bool s_pending_rtc_write  = false;
static char s_ip_str[16]                  = "0.0.0.0";

static wifi_time_notify_cb_t s_on_cfg_changed = NULL;
static wifi_time_notify_cb_t s_on_time_synced = NULL;

/* ============================================================================
 * 内部辅助函数：URL 表单解码与字段提取
 * ============================================================================ */

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/**
 * @brief 解码 application/x-www-form-urlencoded 字符串
 */
static void url_decode(const char *src, char *dst, size_t dst_size)
{
    if (dst_size == 0) {
        return;
    }
    size_t di = 0;
    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_size; si++) {
        if (src[si] == '+') {
            dst[di++] = ' ';
        } else if (src[si] == '%' && src[si + 1] != '\0' && src[si + 2] != '\0') {
            int hi = hex_val(src[si + 1]);
            int lo = hex_val(src[si + 2]);
            if (hi >= 0 && lo >= 0) {
                dst[di++] = (char)((hi << 4) | lo);
                si += 2;
            } else {
                dst[di++] = src[si];
            }
        } else {
            dst[di++] = src[si];
        }
    }
    dst[di] = '\0';
}

/**
 * @brief 从表单正文 (k1=v1&k2=v2) 中提取指定键的解码值
 */
static bool form_get_field(const char *body, const char *key, char *out, size_t out_size)
{
    if (body == NULL || key == NULL || out == NULL || out_size == 0) {
        return false;
    }
    size_t key_len = strlen(key);
    const char *p = body;

    while (*p != '\0') {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);

        if (pair_len > key_len && strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
            size_t raw_len = pair_len - key_len - 1;
            char raw[192];
            if (raw_len >= sizeof(raw)) {
                raw_len = sizeof(raw) - 1;
            }
            memcpy(raw, p + key_len + 1, raw_len);
            raw[raw_len] = '\0';
            url_decode(raw, out, out_size);
            return true;
        }

        if (amp == NULL) {
            break;
        }
        p = amp + 1;
    }
    return false;
}

/* ============================================================================
 * SNTP 时间同步回调与启动
 * ============================================================================ */

static void sntp_sync_cb(struct timeval *tv)
{
    (void)tv;
    /* 仅置位标志，由主循环安全执行 I2C 写入 PCF8563T，避免阻塞 LwIP 线程 */
    s_ntp_synced        = true;
    s_pending_rtc_write = true;
}

static void start_sntp_if_needed(void)
{
    if (!s_sntp_started) {
        esp_sntp_config_t sntp_cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(
            3,
            ESP_SNTP_SERVER_LIST(
                CONFIG_PIXEL_CLOCK_NTP_SERVER1,
                CONFIG_PIXEL_CLOCK_NTP_SERVER2,
                CONFIG_PIXEL_CLOCK_NTP_SERVER3
            )
        );
        sntp_cfg.sync_cb = sntp_sync_cb;
        sntp_cfg.smooth_sync = false;
        sntp_cfg.wait_for_sync = false;

        esp_err_t err = esp_netif_sntp_init(&sntp_cfg);
        if (err == ESP_OK) {
            s_sntp_started = true;
            ESP_LOGI(TAG, "SNTP 已启动 (%s, %s, %s)",
                     CONFIG_PIXEL_CLOCK_NTP_SERVER1,
                     CONFIG_PIXEL_CLOCK_NTP_SERVER2,
                     CONFIG_PIXEL_CLOCK_NTP_SERVER3);
        } else {
            ESP_LOGW(TAG, "SNTP 初始化失败: %s", esp_err_to_name(err));
        }
    } else {
        (void)esp_netif_sntp_start();
    }
}

/* ============================================================================
 * WiFi 重连定时器与事件处理
 * ============================================================================ */

static void reconnect_timer_cb(void *arg)
{
    (void)arg;
    app_config_t cfg;
    app_config_get(&cfg);
    if (cfg.wifi_ssid[0] != '\0') {
        ESP_LOGI(TAG, "尝试重连 WiFi: %s", cfg.wifi_ssid);
        (void)esp_wifi_connect();
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg;
    if (event_base == WIFI_EVENT) {
        switch (event_id) {
            case WIFI_EVENT_STA_START: {
                app_config_t cfg;
                app_config_get(&cfg);
                if (cfg.wifi_ssid[0] != '\0') {
                    if (!s_ap_active) {
                        s_wifi_state = WIFI_STATE_CONNECTING;
                    }
                    (void)esp_wifi_connect();
                }
                break;
            }
            case WIFI_EVENT_STA_DISCONNECTED: {
                snprintf(s_ip_str, sizeof(s_ip_str), "0.0.0.0");
                s_wifi_state = s_ap_active ? WIFI_STATE_AP_PORTAL : WIFI_STATE_DISCONNECTED;
                app_config_t cfg;
                app_config_get(&cfg);
                if (cfg.wifi_ssid[0] != '\0' && s_reconnect_timer != NULL) {
                    esp_timer_stop(s_reconnect_timer);
                    esp_timer_start_once(s_reconnect_timer, WIFI_RECONNECT_DELAY_US);
                }
                break;
            }
            default:
                break;
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&event->ip_info.ip));
        ESP_LOGI(TAG, "WiFi 已连接，获取 IP: %s", s_ip_str);
        s_wifi_state = s_ap_active ? WIFI_STATE_AP_PORTAL : WIFI_STATE_CONNECTED;
        start_sntp_if_needed();
    }
}

static void apply_sta_credentials(const char *ssid, const char *pass)
{
    wifi_config_t sta_cfg;
    memset(&sta_cfg, 0, sizeof(sta_cfg));
    strncpy((char *)sta_cfg.sta.ssid, ssid, sizeof(sta_cfg.sta.ssid) - 1);
    strncpy((char *)sta_cfg.sta.password, pass, sizeof(sta_cfg.sta.password) - 1);
    sta_cfg.sta.threshold.authmode = (pass[0] != '\0') ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
}

static void apply_ap_config(void)
{
    wifi_config_t ap_cfg;
    memset(&ap_cfg, 0, sizeof(ap_cfg));
    strncpy((char *)ap_cfg.ap.ssid, CONFIG_PIXEL_CLOCK_AP_SSID, sizeof(ap_cfg.ap.ssid) - 1);
    ap_cfg.ap.ssid_len       = (uint8_t)strlen((char *)ap_cfg.ap.ssid);
    ap_cfg.ap.channel        = 1;
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode       = WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));
}

/* ============================================================================
 * 内嵌 HTTP 网页配网与桌面时钟控制面板
 * ============================================================================ */

static esp_err_t read_post_body(httpd_req_t *req, char *buf, size_t buf_size)
{
    int total = req->content_len;
    if (total <= 0 || (size_t)total >= buf_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    int received = 0;
    while (received < total) {
        int ret = httpd_req_recv(req, buf + received, total - received);
        if (ret <= 0) {
            if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            return ESP_FAIL;
        }
        received += ret;
    }
    buf[received] = '\0';
    return ESP_OK;
}

/**
 * @brief 对输出到 HTML 属性中的字符串进行安全转义，避免特殊字符破坏页面结构
 */
static void html_escape(const char *src, char *dst, size_t dst_size)
{
    if (dst_size == 0) {
        return;
    }
    size_t di = 0;
    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_size; si++) {
        const char *rep = NULL;
        switch (src[si]) {
            case '&':  rep = "&amp;";  break;
            case '<':  rep = "&lt;";   break;
            case '>':  rep = "&gt;";   break;
            case '"':  rep = "&quot;"; break;
            case '\'': rep = "&#39;";  break;
            default:   break;
        }
        if (rep != NULL) {
            size_t rlen = strlen(rep);
            if (di + rlen >= dst_size) {
                break;
            }
            memcpy(dst + di, rep, rlen);
            di += rlen;
        } else {
            dst[di++] = src[si];
        }
    }
    dst[di] = '\0';
}

static esp_err_t http_root_get_handler(httpd_req_t *req)
{
    app_config_t cfg;
    app_config_get(&cfg);

    aht_data_t env;
    aht_sensor_get_cached(&env);

    time_t now = 0;
    struct tm tm_now;
    time(&now);
    localtime_r(&now, &tm_now);

    char time_buf[64];
    snprintf(time_buf, sizeof(time_buf), "%04d-%02d-%02d %02d:%02d:%02d",
             tm_now.tm_year + 1900, tm_now.tm_mon + 1, tm_now.tm_mday,
             tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec);

    char env_buf[64];
    if (env.valid) {
        snprintf(env_buf, sizeof(env_buf), "%.1f °C / %.1f %%", env.temperature, env.humidity);
    } else {
        snprintf(env_buf, sizeof(env_buf), "未就绪");
    }

    char ssid_escaped[128];
    html_escape(cfg.wifi_ssid, ssid_escaped, sizeof(ssid_escaped));

    const size_t html_buf_size = 4096;
    char *html = malloc(html_buf_size);
    if (html == NULL) {
        httpd_resp_send_500(req);
        return ESP_ERR_NO_MEM;
    }

    snprintf(html, html_buf_size,
        "<!DOCTYPE html><html lang='zh-CN'><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>ESP PixelClock 控制台</title>"
        "<style>"
        "body{font-family:sans-serif;max-width:460px;margin:16px auto;padding:0 14px;background:#111827;color:#f3f4f6;}"
        ".card{background:#1f2937;border-radius:10px;padding:14px;margin-bottom:14px;}"
        "h2{margin:0 0 10px;font-size:18px;color:#38bdf8;}"
        "label{display:block;margin:8px 0 4px;font-size:14px;color:#cbd5e1;}"
        "input,select,button{width:100%%;padding:8px;border-radius:6px;border:1px solid #374151;"
        "background:#111827;color:#f9fafb;box-sizing:border-box;font-size:14px;}"
        "button{background:#0284c7;border:none;margin-top:10px;cursor:pointer;font-weight:bold;}"
        "button.sec{background:#374151;}"
        ".row{display:flex;justify-content:space-between;padding:4px 0;font-size:14px;}"
        "</style></head><body>"
        "<div class='card'><h2>ESP_PixelClock 状态</h2>"
        "<div class='row'><span>当前时间</span><b>%s</b></div>"
        "<div class='row'><span>温湿度 (AHT20)</span><b>%s</b></div>"
        "<div class='row'><span>WiFi IP / NTP</span><b>%s (%s)</b></div>"
        "<form method='POST' action='/api/sync'><button class='sec' type='submit'>立即 NTP 校时</button></form>"
        "</div>"
        "<div class='card'><h2>显示与氛围灯控制</h2>"
        "<form method='POST' action='/api/ctrl'>"
        "<label>显示模式</label><select name='view'>"
        "<option value='0'%s>时钟 + 温湿度</option>"
        "<option value='1'%s>时钟 + 日期星期</option>"
        "<option value='2'%s>大号时钟 + 秒条</option>"
        "<option value='3'%s>温湿度详情</option>"
        "<option value='4'%s>自动轮播</option></select>"
        "<label>点阵亮度 (0~15)</label><input type='number' name='sbri' min='0' max='15' value='%u'>"
        "<label>氛围灯模式</label><select name='lmode'>"
        "<option value='0'%s>彩虹流光</option>"
        "<option value='1'%s>暖色呼吸</option>"
        "<option value='2'%s>温度联动</option>"
        "<option value='3'%s>极光流动</option>"
        "<option value='4'%s>静谧青色</option>"
        "<option value='5'%s>关闭</option></select>"
        "<label>氛围灯亮度 (0~120)</label><input type='number' name='lbri' min='0' max='120' value='%u'>"
        "<label>时间制式</label><select name='h24'>"
        "<option value='1'%s>24 小时制</option><option value='0'%s>12 小时制</option></select>"
        "<button type='submit'>保存并应用</button></form></div>"
        "<div class='card'><h2>WiFi 配网设置</h2>"
        "<form method='POST' action='/api/wifi'>"
        "<label>WiFi 名称 (SSID)</label><input name='ssid' maxlength='32' value='%s' required>"
        "<label>WiFi 密码</label><input type='password' name='pass' maxlength='64' placeholder='开放网络可留空'>"
        "<button type='submit'>保存并连接 WiFi</button></form></div>"
        "</body></html>",
        time_buf,
        env_buf,
        s_ip_str,
        s_ntp_synced ? "已同步" : "未同步",
        cfg.view_mode == 0 ? " selected" : "",
        cfg.view_mode == 1 ? " selected" : "",
        cfg.view_mode == 2 ? " selected" : "",
        cfg.view_mode == 3 ? " selected" : "",
        cfg.view_mode == 4 ? " selected" : "",
        cfg.screen_brightness,
        cfg.led_mode == 0 ? " selected" : "",
        cfg.led_mode == 1 ? " selected" : "",
        cfg.led_mode == 2 ? " selected" : "",
        cfg.led_mode == 3 ? " selected" : "",
        cfg.led_mode == 4 ? " selected" : "",
        cfg.led_mode == 5 ? " selected" : "",
        cfg.led_brightness,
        cfg.hour_24 ? " selected" : "",
        cfg.hour_24 ? "" : " selected",
        ssid_escaped
    );

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    esp_err_t err = httpd_resp_send(req, html, HTTPD_RESP_USE_STRLEN);
    free(html);
    return err;
}

static esp_err_t http_ctrl_post_handler(httpd_req_t *req)
{
    char body[HTTP_POST_MAX_LEN];
    if (read_post_body(req, body, sizeof(body)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid form body");
        return ESP_FAIL;
    }

    app_config_t cfg;
    app_config_get(&cfg);

    char val[16];
    if (form_get_field(body, "view", val, sizeof(val))) {
        int v = atoi(val);
        if (v >= 0 && v < CLOCK_VIEW_COUNT) cfg.view_mode = (uint8_t)v;
    }
    if (form_get_field(body, "sbri", val, sizeof(val))) {
        int v = atoi(val);
        if (v < 0) v = 0;
        if (v > 15) v = 15;
        cfg.screen_brightness = (uint8_t)v;
    }
    if (form_get_field(body, "lmode", val, sizeof(val))) {
        int v = atoi(val);
        if (v >= 0 && v < WS2812_MODE_COUNT) cfg.led_mode = (uint8_t)v;
    }
    if (form_get_field(body, "lbri", val, sizeof(val))) {
        int v = atoi(val);
        if (v < 0) v = 0;
        if (v > 120) v = 120;
        cfg.led_brightness = (uint8_t)v;
    }
    if (form_get_field(body, "h24", val, sizeof(val))) {
        cfg.hour_24 = (atoi(val) != 0);
    }

    (void)app_config_save(&cfg);
    if (s_on_cfg_changed != NULL) {
        s_on_cfg_changed();
    }

    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

static esp_err_t http_wifi_post_handler(httpd_req_t *req)
{
    char body[HTTP_POST_MAX_LEN];
    if (read_post_body(req, body, sizeof(body)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid form body");
        return ESP_FAIL;
    }

    char ssid[33] = { 0 };
    char pass[65] = { 0 };
    if (!form_get_field(body, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "SSID cannot be empty");
        return ESP_FAIL;
    }
    (void)form_get_field(body, "pass", pass, sizeof(pass));

    ESP_LOGI(TAG, "收到网页配网请求: SSID=%s", ssid);
    (void)app_config_set_wifi(ssid, pass);

    /* 应用新凭据并立即发起连接 */
    (void)esp_wifi_disconnect();
    apply_sta_credentials(ssid, pass);
    (void)esp_wifi_connect();

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req,
        "<!DOCTYPE html><html lang='zh-CN'><head><meta charset='utf-8'>"
        "<meta http-equiv='refresh' content='3;url=/'></head>"
        "<body style='font-family:sans-serif;background:#111827;color:#f3f4f6;padding:24px;'>"
        "<h3>WiFi 凭据已保存，正在连接路由器...</h3>"
        "<p>3 秒后自动返回控制台。</p></body></html>");
    return ESP_OK;
}

static esp_err_t http_sync_post_handler(httpd_req_t *req)
{
    wifi_time_trigger_ntp_sync();
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

static void start_web_server(void)
{
    if (s_httpd != NULL) {
        return;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 6144;
    config.max_uri_handlers = 6;

    if (httpd_start(&s_httpd, &config) != ESP_OK) {
        ESP_LOGW(TAG, "HTTP 控制台启动失败");
        return;
    }

    static const httpd_uri_t uri_root = {
        .uri = "/", .method = HTTP_GET, .handler = http_root_get_handler
    };
    static const httpd_uri_t uri_ctrl = {
        .uri = "/api/ctrl", .method = HTTP_POST, .handler = http_ctrl_post_handler
    };
    static const httpd_uri_t uri_wifi = {
        .uri = "/api/wifi", .method = HTTP_POST, .handler = http_wifi_post_handler
    };
    static const httpd_uri_t uri_sync = {
        .uri = "/api/sync", .method = HTTP_POST, .handler = http_sync_post_handler
    };

    httpd_register_uri_handler(s_httpd, &uri_root);
    httpd_register_uri_handler(s_httpd, &uri_ctrl);
    httpd_register_uri_handler(s_httpd, &uri_wifi);
    httpd_register_uri_handler(s_httpd, &uri_sync);

    ESP_LOGI(TAG, "HTTP 网页配网/控制台已启动 (端口 80)");
}

/* ============================================================================
 * 公共 API 实现
 * ============================================================================ */

void wifi_time_init_timezone_and_rtc(void)
{
    /* 配置 POSIX 本地时区（默认 CST-8 北京时间） */
    setenv("TZ", CONFIG_PIXEL_CLOCK_TIMEZONE, 1);
    tzset();

    /* 开机先从外部 PCF8563T 恢复有效本地时间，确保离线启动即准确 */
    (void)rtc_pcf8563_sync_to_system();
}

void wifi_time_set_callbacks(wifi_time_notify_cb_t on_config_changed,
                             wifi_time_notify_cb_t on_time_synced)
{
    s_on_cfg_changed = on_config_changed;
    s_on_time_synced = on_time_synced;
}

esp_err_t wifi_time_mgr_init(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    s_sta_netif = esp_netif_create_default_wifi_sta();
    s_ap_netif  = esp_netif_create_default_wifi_ap();
    (void)s_sta_netif;
    (void)s_ap_netif;

    wifi_init_config_t wifi_init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wifi_init_cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    const esp_timer_create_args_t timer_args = {
        .callback = &reconnect_timer_cb,
        .name     = "wifi_reconn",
    };
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &s_reconnect_timer));

    app_config_t cfg;
    app_config_get(&cfg);

    if (cfg.wifi_ssid[0] != '\0') {
        /* 已存在 WiFi 凭据：以纯 STA 模式启动联网 */
        s_ap_active  = false;
        s_wifi_state = WIFI_STATE_CONNECTING;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        apply_sta_credentials(cfg.wifi_ssid, cfg.wifi_pass);
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_LOGI(TAG, "正在连接已保存 WiFi: %s", cfg.wifi_ssid);
    } else {
        /* 首次未配网：启动 AP+STA 配网热点 */
        s_ap_active  = true;
        s_wifi_state = WIFI_STATE_AP_PORTAL;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
        apply_ap_config();
        ESP_ERROR_CHECK(esp_wifi_start());
        ws2812_set_hint(WS2812_HINT_AP_CONFIG, 0);
        ESP_LOGI(TAG, "未配置 WiFi，已开启热点 '%s'，请连接后访问 http://192.168.4.1",
                 CONFIG_PIXEL_CLOCK_AP_SSID);
    }

    start_web_server();
    return ESP_OK;
}

void wifi_time_set_ap_mode(bool enable)
{
    if (enable == s_ap_active) {
        return;
    }

    app_config_t cfg;
    app_config_get(&cfg);

    if (enable) {
        s_ap_active  = true;
        s_wifi_state = WIFI_STATE_AP_PORTAL;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
        apply_ap_config();
        if (cfg.wifi_ssid[0] != '\0') {
            apply_sta_credentials(cfg.wifi_ssid, cfg.wifi_pass);
        }
        ws2812_set_hint(WS2812_HINT_AP_CONFIG, 0);
        ESP_LOGI(TAG, "已开启配网热点 '%s' (http://192.168.4.1)", CONFIG_PIXEL_CLOCK_AP_SSID);
    } else {
        s_ap_active = false;
        ws2812_set_hint(WS2812_HINT_NONE, 0);
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        if (cfg.wifi_ssid[0] != '\0') {
            apply_sta_credentials(cfg.wifi_ssid, cfg.wifi_pass);
            s_wifi_state = WIFI_STATE_CONNECTING;
            (void)esp_wifi_connect();
        } else {
            s_wifi_state = WIFI_STATE_DISCONNECTED;
        }
        ESP_LOGI(TAG, "已关闭配网热点，切换至 STA 模式");
    }
}

void wifi_time_trigger_ntp_sync(void)
{
    if (s_sntp_started) {
        (void)esp_sntp_restart();
        ESP_LOGI(TAG, "已触发手动 NTP 重新校时");
    } else if (strcmp(s_ip_str, "0.0.0.0") != 0) {
        start_sntp_if_needed();
    } else {
        ESP_LOGW(TAG, "当前未联网，无法执行 NTP 校时");
    }
}

wifi_state_t wifi_time_get_state(void)
{
    return s_wifi_state;
}

bool wifi_time_is_ntp_synced(void)
{
    return s_ntp_synced;
}

bool wifi_time_is_ap_active(void)
{
    return s_ap_active;
}

void wifi_time_mgr_poll(void)
{
    if (s_pending_rtc_write) {
        s_pending_rtc_write = false;
        /* 将 NTP 同步后的最新本地时间回写至 PCF8563T，实现掉电保持 */
        (void)rtc_pcf8563_sync_from_system();

        /* 配网热点开启状态下若已连上路由器并完成校时，仍保留短时绿色同步提示 */
        if (!s_ap_active) {
            ws2812_set_hint(WS2812_HINT_NTP_SYNCED, 1500);
        }
        if (s_on_time_synced != NULL) {
            s_on_time_synced();
        }
    }
}
