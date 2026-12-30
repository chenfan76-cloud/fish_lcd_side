/**
 * ============================================================
 * 文件名  : wifista.h
 * 功  能  : ESP32-S3 WiFi STA 模式连接对外接口声明
 * 说  明  : 参考 24_NTCTime 项目结构，修改下方 DEFAULT_SSID / DEFAULT_PWD 即可更换热点
 * ============================================================
 */
#ifndef __WIFISTA_H_
#define __WIFISTA_H_

#define DEFAULT_SSID "YOUR_SSID"
#define DEFAULT_PWD  "YOUR_PWD"

/**
 * @brief 初始化并启动 WiFi STA 连接（断线自动重连）
 */
void wifista_init(void);

#endif /* __WIFISTA_H_ */
