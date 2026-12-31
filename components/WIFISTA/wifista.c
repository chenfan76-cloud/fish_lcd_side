/**
 * ============================================================
 * 文件名  : wifista.c
 * 功  能  : ESP32-S3 WiFi STA 自动联网 + SoftAP Web 配网实现
 * 流  程  :
 *   1. 读取 NVS("wifi_cfg") 中保存的 ssid/pwd
 *   2. 若有保存配置 -> STA 模式尝试连接（最多重试 8 次）
 *      连接失败则自动回退到 SoftAP 配网模式
 *   3. 若无保存配置 -> 直接开启 SoftAP (FISH_LCD_SETUP) 并启动 HTTP 服务器
 *      手机连接热点并访问 http://192.168.4.1 提交 WiFi 账号密码
 *      保存至 NVS 后切换 STA 联网，联网成功即进入水族馆主画面
 * ============================================================
 */
#include "wifista.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "wifista";

#define NVS_NAMESPACE       "wifi_cfg"
#define NVS_KEY_SSID        "ssid"
#define NVS_KEY_PWD         "pwd"
#define MAX_STA_RETRY       8

static volatile wifista_state_t s_state = WIFI_STATE_IDLE;
static int s_retry_count = 0;
static bool s_netif_inited = false;
static bool s_handlers_registered = false;
static esp_netif_t *s_sta_netif = NULL;
static esp_netif_t *s_ap_netif = NULL;
static httpd_handle_t s_httpd = NULL;

static char s_pending_ssid[33] = {0};
static char s_pending_pwd[65] = {0};

/* ---------- 手机配网 HTML 页面（简洁响应式，适配手机竖屏） ---------- */
static const char k_config_html[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>ESP32 Aquarium WiFi</title>"
    "<style>"
    "body{margin:0;padding:24px;font-family:-apple-system,sans-serif;background:#081c2e;color:#e6f4ff;}"
    ".card{max-width:360px;margin:20px auto;background:#0f2d47;border-radius:14px;padding:22px;box-shadow:0 8px 24px rgba(0,0,0,.35);}"
    "h2{margin:0 0 8px;font-size:20px;color:#7de2ff;}"
    "p{margin:0 0 18px;font-size:13px;color:#b2d4ea;}"
    "label{display:block;font-size:13px;margin:12px 0 6px;color:#cce8fb;}"
    "input{width:100%;box-sizing:border-box;padding:11px 12px;border-radius:8px;border:1px solid #2b5a80;background:#0a2033;color:#fff;font-size:15px;}"
    "button{margin-top:20px;width:100%;padding:12px;border:0;border-radius:8px;background:#19a3d6;color:#fff;font-size:16px;font-weight:bold;}"
    "</style></head><body><div class='card'>"
    "<h2>水族馆 WiFi 配网</h2>"
    "<p>请输入要连接的 2.4GHz WiFi 名称与密码，提交后设备将自动联网并进入水族馆画面。</p>"
    "<form method='GET' action='/save'>"
    "<label>WiFi 名称 (SSID)</label>"
    "<input name='ssid' maxlength='32' required placeholder='例如: MyWiFi'>"
    "<label>WiFi 密码 (Password)</label>"
    "<input name='pwd' type='password' maxlength='64' placeholder='无密码可留空'>"
    "<button type='submit'>保存并连接</button>"
    "</form></div></body></html>";

static const char k_saved_html[] =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>已保存</title>"
    "<style>body{margin:0;padding:32px;font-family:-apple-system,sans-serif;background:#081c2e;color:#e6f4ff;text-align:center;}"
    ".card{max-width:340px;margin:40px auto;background:#0f2d47;border-radius:14px;padding:24px;}"
    "h2{color:#6df0a8;margin-top:0;}p{color:#cce8fb;font-size:14px;line-height:1.6;}</style></head>"
    "<body><div class='card'><h2>配置已保存</h2>"
    "<p>正在连接您设置的 WiFi...<br>连接成功后屏幕将自动进入水族馆画面。</p>"
    "</div></body></html>";

/* ---------- NVS 读写 ---------- */
static bool load_wifi_creds(char *ssid, size_t ssid_len, char *pwd, size_t pwd_len)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t s_sz = ssid_len;
    size_t p_sz = pwd_len;
    esp_err_t e1 = nvs_get_str(h, NVS_KEY_SSID, ssid, &s_sz);
    esp_err_t e2 = nvs_get_str(h, NVS_KEY_PWD, pwd, &p_sz);
    nvs_close(h);
    if (e1 == ESP_OK && ssid[0] != '\0') {
        if (e2 != ESP_OK) {
            pwd[0] = '\0';
        }
        return true;
    }
    return false;
}

static esp_err_t save_wifi_creds(const char *ssid, const char *pwd)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(h, NVS_KEY_SSID, ssid);
    if (err == ESP_OK) {
        err = nvs_set_str(h, NVS_KEY_PWD, pwd);
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

/* ---------- URL 解码 ---------- */
static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode(char *dst, size_t dst_len, const char *src)
{
    size_t i = 0;
    while (*src && i + 1 < dst_len) {
        if (*src == '+') {
            dst[i++] = ' ';
            src++;
        } else if (*src == '%' && isxdigit((unsigned char)src[1]) && isxdigit((unsigned char)src[2])) {
            int hi = hex_val(src[1]);
            int lo = hex_val(src[2]);
            dst[i++] = (char)((hi << 4) | lo);
            src += 3;
        } else {
            dst[i++] = *src++;
        }
    }
    dst[i] = '\0';
}

/* ---------- 异步切换 STA 连接任务（让 HTTP 响应先返回给手机） ---------- */
static void stop_httpd(void)
{
    if (s_httpd != NULL) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
}

static void start_sta_with_creds(const char *ssid, const char *pwd)
{
    wifi_config_t wifi_cfg;
    memset(&wifi_cfg, 0, sizeof(wifi_cfg));
    strncpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid) - 1);
    strncpy((char *)wifi_cfg.sta.password, pwd, sizeof(wifi_cfg.sta.password) - 1);
    wifi_cfg.sta.threshold.authmode = (pwd[0] == '\0') ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;

    s_retry_count = 0;
    s_state = WIFI_STATE_CONNECTING;

    ESP_ERROR_CHECK(esp_wifi_stop());
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "切换为 STA 模式，正在连接: %s", ssid);
}

static void switch_to_sta_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(800));
    stop_httpd();
    start_sta_with_creds(s_pending_ssid, s_pending_pwd);
    vTaskDelete(NULL);
}

/* ---------- HTTP 配网服务器 ---------- */
static esp_err_t root_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, k_config_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t save_get_handler(httpd_req_t *req)
{
    char query[256] = {0};
    char raw_ssid[96] = {0};
    char raw_pwd[160] = {0};

    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        httpd_query_key_value(query, "ssid", raw_ssid, sizeof(raw_ssid));
        httpd_query_key_value(query, "pwd", raw_pwd, sizeof(raw_pwd));
    }

    url_decode(s_pending_ssid, sizeof(s_pending_ssid), raw_ssid);
    url_decode(s_pending_pwd, sizeof(s_pending_pwd), raw_pwd);

    if (s_pending_ssid[0] == '\0') {
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        return httpd_resp_send(req, "SSID cannot be empty", HTTPD_RESP_USE_STRLEN);
    }

    ESP_LOGI(TAG, "收到手机配网提交: SSID=%s", s_pending_ssid);
    save_wifi_creds(s_pending_ssid, s_pending_pwd);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, k_saved_html, HTTPD_RESP_USE_STRLEN);

    xTaskCreate(switch_to_sta_task, "wifi_sw", 3072, NULL, 5, NULL);
    return ESP_OK;
}

static void start_httpd(void)
{
    if (s_httpd != NULL) {
        return;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;

    if (httpd_start(&s_httpd, &config) == ESP_OK) {
        static const httpd_uri_t root_uri = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = root_get_handler,
            .user_ctx = NULL,
        };
        static const httpd_uri_t save_uri = {
            .uri = "/save",
            .method = HTTP_GET,
            .handler = save_get_handler,
            .user_ctx = NULL,
        };
        httpd_register_uri_handler(s_httpd, &root_uri);
        httpd_register_uri_handler(s_httpd, &save_uri);
        ESP_LOGI(TAG, "Web 配网服务器已启动: %s", WIFI_CONFIG_URL);
    } else {
        ESP_LOGE(TAG, "Web 配网服务器启动失败");
    }
}

/* ---------- WiFi 事件回调 ---------- */
static void wifista_event_handler(void *arg, esp_event_base_t event_base,
                                  int32_t event_id, void *event_data)
{
    (void)arg;
    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START) {
            ESP_LOGI(TAG, "WiFi STA 启动，尝试连接...");
            esp_wifi_connect();
        } else if (event_id == WIFI_EVENT_STA_CONNECTED) {
            ESP_LOGI(TAG, "WiFi STA 已连接 AP");
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED) {
            if (s_state == WIFI_STATE_PROVISIONING) {
                return;
            }
            if (s_retry_count < MAX_STA_RETRY) {
                s_retry_count++;
                ESP_LOGW(TAG, "WiFi 断开，重试 (%d/%d)...", s_retry_count, MAX_STA_RETRY);
                esp_wifi_connect();
            } else {
                ESP_LOGW(TAG, "多次连接失败，自动进入 SoftAP 手机配网模式");
                wifista_start_provisioning();
            }
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "获取 IP 成功: " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_count = 0;
        s_state = WIFI_STATE_CONNECTED;
    }
}

static void ensure_base_init(void)
{
    if (!s_netif_inited) {
        ESP_ERROR_CHECK(esp_netif_init());
        ESP_ERROR_CHECK(esp_event_loop_create_default());
        s_sta_netif = esp_netif_create_default_wifi_sta();
        s_ap_netif = esp_netif_create_default_wifi_ap();
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&cfg));
        s_netif_inited = true;
    }
    if (!s_handlers_registered) {
        ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifista_event_handler, NULL));
        ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifista_event_handler, NULL));
        s_handlers_registered = true;
    }
}

void wifista_start_provisioning(void)
{
    ensure_base_init();
    s_state = WIFI_STATE_PROVISIONING;

    wifi_config_t ap_cfg;
    memset(&ap_cfg, 0, sizeof(ap_cfg));
    strncpy((char *)ap_cfg.ap.ssid, WIFI_AP_SSID, sizeof(ap_cfg.ap.ssid) - 1);
    ap_cfg.ap.ssid_len = (uint8_t)strlen(WIFI_AP_SSID);
    ap_cfg.ap.channel = 1;
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_OPEN;

    esp_wifi_stop();
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());

    start_httpd();
    ESP_LOGI(TAG, "已开启配网热点: %s，请用手机访问 %s", WIFI_AP_SSID, WIFI_CONFIG_URL);
}

void wifista_init(void)
{
    ensure_base_init();

    char ssid[33] = {0};
    char pwd[65] = {0};
    if (load_wifi_creds(ssid, sizeof(ssid), pwd, sizeof(pwd))) {
        ESP_LOGI(TAG, "检测到已保存 WiFi: %s，直接尝试连接", ssid);
        start_sta_with_creds(ssid, pwd);
    } else {
        ESP_LOGI(TAG, "未检测到已保存 WiFi，启动手机配网页面");
        wifista_start_provisioning();
    }
}

bool wifista_is_connected(void)
{
    return (s_state == WIFI_STATE_CONNECTED);
}

bool wifista_is_provisioning(void)
{
    return (s_state == WIFI_STATE_PROVISIONING);
}

wifista_state_t wifista_get_state(void)
{
    return s_state;
}

const char *wifista_get_ap_ssid(void)
{
    return WIFI_AP_SSID;
}

const char *wifista_get_config_url(void)
{
    return WIFI_CONFIG_URL;
}
