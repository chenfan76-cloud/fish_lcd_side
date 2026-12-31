/**
 * ============================================================
 * 文件名  : wifi_ui.h
 * 功  能  : 240x240 LCD 开机手机配网界面（提示文字 + 可扫码 URL 二维码）
 * ============================================================
 */
#ifndef __WIFI_UI_H_
#define __WIFI_UI_H_

#include <stdint.h>

/**
 * @brief 在 240x240 帧缓冲中绘制开机 WiFi 配网页面（含热点名与网址二维码）
 *
 * @param fb          帧缓冲指针（RGB565，240x240）
 * @param ap_ssid     配网热点名称（如 "FISH_LCD_SETUP"）
 * @param config_url  配网网页 URL（长度 <= 32 字节，如 "http://192.168.4.1"）
 * @param connecting  true=正在连接已保存 WiFi，false=等待手机扫码配网
 */
void wifi_ui_render(uint16_t *fb, const char *ap_ssid, const char *config_url, int connecting);

#endif /* __WIFI_UI_H_ */
