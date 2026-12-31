/**
 * ============================================================
 * 文件名  : wifista.h
 * 功  能  : ESP32-S3 WiFi STA 连接与手机配网（SoftAP + Web 表单）对外接口
 * 说  明  : 首次上电或未保存 WiFi 凭据时，自动开启热点 FISH_LCD_SETUP，
 *           手机连接后访问 http://192.168.4.1 即可填写路由器 WiFi 名称与密码，
 *           保存至 NVS 并自动切换为 STA 模式联网。
 * ============================================================
 */
#ifndef __WIFISTA_H_
#define __WIFISTA_H_

#include <stdbool.h>

/** 配网热点名称（无密码开放热点，方便手机快速连接） */
#define WIFI_AP_SSID        "FISH_LCD_SETUP"
/** 配网页面访问地址 */
#define WIFI_CONFIG_URL     "http://192.168.4.1"

/** 保留默认占位宏，兼容旧代码 */
#define DEFAULT_SSID        "YOUR_SSID"
#define DEFAULT_PWD         "YOUR_PWD"

/** WiFi 当前运行状态 */
typedef enum {
    WIFI_STATE_IDLE = 0,
    WIFI_STATE_CONNECTING,      /**< 正在连接已保存的 WiFi */
    WIFI_STATE_PROVISIONING,    /**< 已开启配网热点，等待手机提交配置 */
    WIFI_STATE_CONNECTED,       /**< STA 已成功获取 IP */
} wifista_state_t;

/**
 * @brief 初始化 WiFi 模块
 *        若 NVS 中已保存凭据则尝试 STA 联网；否则直接进入 AP 手机配网模式。
 */
void wifista_init(void);

/**
 * @brief 强制进入 AP 手机配网模式（供需要重新配网时调用）
 */
void wifista_start_provisioning(void);

/**
 * @brief 查询 STA 是否已成功连接路由器并获取 IP
 */
bool wifista_is_connected(void);

/**
 * @brief 查询当前是否处于手机配网模式
 */
bool wifista_is_provisioning(void);

/**
 * @brief 获取当前 WiFi 状态枚举
 */
wifista_state_t wifista_get_state(void);

/**
 * @brief 获取配网热点名称
 */
const char *wifista_get_ap_ssid(void);

/**
 * @brief 获取配网网页 URL
 */
const char *wifista_get_config_url(void);

#endif /* __WIFISTA_H_ */
