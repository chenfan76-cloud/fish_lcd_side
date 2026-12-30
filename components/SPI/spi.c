/**
 * ============================================================
 * 文件名  : spi.c
 * 功  能  : ESP32-S3 SPI 主机驱动实现（LCD 高速 DMA 数据通道）
 * 说  明  : 默认使用 SPI2_HOST，引脚与时钟频率可通过 idf.py menuconfig
 *           中的 "Fish LCD Configuration" 菜单配置：
 *           MOSI=GPIO11 / SCLK=GPIO12 / CS=GPIO48 / 时钟=20MHz
 * ============================================================
 */
#include "spi.h"

#include "esp_check.h"
#include "sdkconfig.h"

static const char *TAG = "spi";

spi_device_handle_t spi2_handle = NULL;

esp_err_t spi2_init(void)
{
    /* 根据 Kconfig 选择 SPI2_HOST 或 SPI3_HOST */
    spi_host_device_t spi_host = (CONFIG_LCD_SPI_HOST_NUM == 2) ? SPI3_HOST : SPI2_HOST;

    /* 第一步：配置 SPI 总线引脚与单次最大 DMA 传输字节数（覆盖整屏 240x240x2） */
    spi_bus_config_t bus_cfg = {
        .sclk_io_num = CONFIG_LCD_PIN_SCLK,
        .mosi_io_num = CONFIG_LCD_PIN_MOSI,
        .miso_io_num = -1, /* LCD 仅写入不回读，不使用 MISO */
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 240 * 240 * 2,
        .flags = SPICOMMON_BUSFLAG_MASTER,
    };
    ESP_RETURN_ON_ERROR(
        spi_bus_initialize(spi_host, &bus_cfg, SPI_DMA_CH_AUTO),
        TAG,
        "SPI 总线初始化失败"
    );

    /* 第二步：配置挂载在总线上的 LCD 从机设备参数
     * ST7789 使用 SPI Mode 0 (CPOL=0, CPHA=0)；
     * 20MHz 在杜邦线接线条件下可稳定传输整屏数据不丢字节 */
    spi_device_interface_config_t dev_cfg = {
        .clock_source = SPI_CLK_SRC_DEFAULT,
        .clock_speed_hz = CONFIG_LCD_PIXEL_CLOCK_MHZ * 1000 * 1000,
        .mode = 0,
        .spics_io_num = CONFIG_LCD_PIN_CS, /* 由硬件驱动自动管理 CS 片选信号 */
        .queue_size = 7,
    };
    ESP_RETURN_ON_ERROR(
        spi_bus_add_device(spi_host, &dev_cfg, &spi2_handle),
        TAG,
        "SPI 添加 LCD 设备失败"
    );

    return ESP_OK;
}

void spi2_write_data(const uint8_t *data, size_t len)
{
    if (len == 0 || data == NULL) {
        return;
    }

    spi_transaction_t t = {
        .length = len * 8, /* SPI 事务长度单位为 bit */
        .tx_buffer = data,
    };
    /* 轮询等待 DMA 发送完成，确保下一条命令/DC 切换不会打断当前传输 */
    ESP_ERROR_CHECK(spi_device_polling_transmit(spi2_handle, &t));
}
