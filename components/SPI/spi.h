/**
 * ============================================================
 * 文件名  : spi.h
 * 功  能  : ESP32-S3 SPI2 主机驱动对外接口声明（用于 LCD 屏幕通信）
 * ============================================================
 */
#ifndef __SPI_H_
#define __SPI_H_

#include <stddef.h>
#include <stdint.h>
#include "driver/spi_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** SPI 从机设备句柄（在 spi.c 中初始化并维护） */
extern spi_device_handle_t spi2_handle;

/**
 * @brief 初始化 SPI 总线并挂载 ST7789 LCD 从机设备
 * @note  引脚、SPI 主机号与时钟频率由 Kconfig (menuconfig) 配置
 * @return ESP_OK 表示成功，其余为 ESP-IDF 错误码
 */
esp_err_t spi2_init(void);

/**
 * @brief 通过 SPI 发送指定长度的数据块（轮询式 DMA 传输）
 * @param data 待发送数据的首地址（大块数据应位于 DMA 可访问内存中）
 * @param len  发送字节数（需小于等于总线初始化时的 max_transfer_sz）
 */
void spi2_write_data(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* __SPI_H_ */
