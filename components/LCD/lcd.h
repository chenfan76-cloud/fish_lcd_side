/**
 * ============================================================
 * 文件名  : lcd.h
 * 功  能  : ST7789 240x240 SPI 液晶屏驱动对外接口与颜色工具定义
 * ============================================================
 */
#ifndef __LCD_H_
#define __LCD_H_

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 屏幕分辨率定义 */
#define LCD_WIDTH  240
#define LCD_HEIGHT 240

/**
 * @brief 将 8 位 R、G、B 颜色转换为 SPI 大端字节序的 RGB565 像素值
 * @note  ESP32-S3 为小端架构，SPI DMA 按内存低字节到高字节发送，
 *        而 ST7789 要求先收高字节 (RRRRRGGG)、后收低字节 (GGGBBBBB)，
 *        因此在此处预先交换高低字节，刷屏时即可直接 DMA 发送整个帧缓冲。
 */
static inline uint16_t lcd_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    return (uint16_t)((c << 8) | (c >> 8));
}

/**
 * @brief 初始化 ST7789 液晶屏（SPI 总线、控制引脚、硬复位、背光与寄存器序列）
 * @return ESP_OK 表示成功，其余为 ESP-IDF 错误码
 */
esp_err_t lcd_init(void);

/**
 * @brief 获取 240x240 RGB565 帧缓冲区指针（位于内部 DMA RAM）
 * @return 帧缓冲区首地址（共 240 * 240 个 uint16_t 像素）
 */
uint16_t *lcd_get_framebuffer(void);

/**
 * @brief 将帧缓冲区内容分块通过 SPI DMA 刷新到 ST7789 屏幕
 * @return ESP_OK 表示刷新完成
 */
esp_err_t lcd_flush(void);

#ifdef __cplusplus
}
#endif

#endif /* __LCD_H_ */
