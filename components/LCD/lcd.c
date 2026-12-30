/**
 * ============================================================
 * 文件名  : lcd.c
 * 功  能  : ST7789 240x240 液晶屏驱动实现
 * 说  明  : 控制引脚默认分配（可在 menuconfig 中修改）：
 *           RST=GPIO21 / DC=GPIO47 / BL=GPIO40 / CS=GPIO48
 *           初始化序列包含电源偏置、VCOM 与伽马寄存器配置，
 *           确保 240x240 IPS 模组正常点亮显示。
 * ============================================================
 */
#include "lcd.h"
#include "spi.h"

#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "lcd";

/** 每次 SPI DMA 刷屏发送的字节数（240 * 24 * 2 = 11520，整屏分 10 次稳定发送） */
#define LCD_FLUSH_CHUNK_BYTES 11520

/** 全屏帧缓冲区指针：240 * 240 * 2 = 115200 字节 */
static uint16_t *s_framebuffer = NULL;

/**
 * @brief 向屏幕发送 1 字节命令（DC 拉低）
 */
static void lcd_write_cmd(uint8_t cmd)
{
    gpio_set_level(CONFIG_LCD_PIN_DC, 0);
    spi2_write_data(&cmd, 1);
}

/**
 * @brief 向屏幕发送 1 字节参数数据（DC 拉高）
 */
static void lcd_write_data(uint8_t data)
{
    gpio_set_level(CONFIG_LCD_PIN_DC, 1);
    spi2_write_data(&data, 1);
}

/**
 * @brief 向屏幕发送 16 位参数数据（大端序：先高字节后低字节）
 */
static void lcd_write_data16(uint16_t data)
{
    uint8_t buf[2] = {
        (uint8_t)(data >> 8),
        (uint8_t)(data & 0xFF),
    };
    gpio_set_level(CONFIG_LCD_PIN_DC, 1);
    spi2_write_data(buf, 2);
}

/**
 * @brief 设置显存写入窗口区域（闭区间 [x0..x1, y0..y1]）并进入 RAMWR 模式
 */
static void lcd_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    lcd_write_cmd(0x2A); /* CASET: 列地址范围 */
    lcd_write_data16(x0 + CONFIG_LCD_OFFSET_X);
    lcd_write_data16(x1 + CONFIG_LCD_OFFSET_X);

    lcd_write_cmd(0x2B); /* RASET: 行地址范围 */
    lcd_write_data16(y0 + CONFIG_LCD_OFFSET_Y);
    lcd_write_data16(y1 + CONFIG_LCD_OFFSET_Y);

    lcd_write_cmd(0x2C); /* RAMWR: 准备写入像素数据 */
}

esp_err_t lcd_init(void)
{
    /* 1. 在内部 DMA RAM 中分配整屏帧缓冲区，避免额外内存拷贝 */
    size_t fb_bytes = (size_t)LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
    s_framebuffer = heap_caps_malloc(fb_bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    ESP_RETURN_ON_FALSE(s_framebuffer != NULL, ESP_ERR_NO_MEM, TAG, "帧缓冲区分配失败");

    /* 2. 一次性配置所有控制引脚（DC / RST / BL） */
    uint64_t pin_mask = (1ULL << CONFIG_LCD_PIN_DC);
    if (CONFIG_LCD_PIN_RST >= 0) {
        pin_mask |= (1ULL << CONFIG_LCD_PIN_RST);
    }
    if (CONFIG_LCD_PIN_BL >= 0) {
        pin_mask |= (1ULL << CONFIG_LCD_PIN_BL);
    }
    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_OUTPUT,
        .pin_bit_mask = pin_mask,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&io_conf), TAG, "LCD 控制引脚配置失败");

    /* 3. 初始化 SPI 总线并挂载 LCD 设备 */
    ESP_RETURN_ON_ERROR(spi2_init(), TAG, "SPI 初始化失败");

    /* 4. 硬复位 ST7789 控制器（低电平保持 100ms 后释放并等待稳定） */
    if (CONFIG_LCD_PIN_RST >= 0) {
        gpio_set_level(CONFIG_LCD_PIN_RST, 0);
        vTaskDelay(pdMS_TO_TICKS(100));
        gpio_set_level(CONFIG_LCD_PIN_RST, 1);
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    /* 5. 点亮背光 */
    if (CONFIG_LCD_PIN_BL >= 0) {
        gpio_set_level(CONFIG_LCD_PIN_BL, CONFIG_LCD_BL_ACTIVE_HIGH ? 1 : 0);
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    vTaskDelay(pdMS_TO_TICKS(100));

    /* 6. 发送厂商 ST7789 寄存器初始化序列 */
    lcd_write_cmd(0x11); /* SLPOUT: 退出睡眠模式 */
    vTaskDelay(pdMS_TO_TICKS(120));

    lcd_write_cmd(0xB2); /* PORCTRL: 帧前后廊时序 */
    lcd_write_data(0x0C);
    lcd_write_data(0x0C);
    lcd_write_data(0x00);
    lcd_write_data(0x33);
    lcd_write_data(0x33);

    lcd_write_cmd(0x35); /* TEON: 开启撕裂效应同步输出 */
    lcd_write_data(0x00);

    /* MADCTL: 内存扫描方向控制（MV=XY交换, MX=X镜像, MY=Y镜像） */
    uint8_t madctl = 0x00;
#ifdef CONFIG_LCD_SWAP_XY
    madctl |= 0x20;
#endif
#ifdef CONFIG_LCD_MIRROR_X
    madctl |= 0x40;
#endif
#ifdef CONFIG_LCD_MIRROR_Y
    madctl |= 0x80;
#endif
    lcd_write_cmd(0x36);
    lcd_write_data(madctl);
    lcd_write_data(0xA0);

    lcd_write_cmd(0x3A); /* COLMOD: 16 位 RGB565 色彩格式 */
    lcd_write_data(0x05);

    lcd_write_cmd(0xB7); /* GCTRL: 栅极驱动电压 */
    lcd_write_data(0x35);

    lcd_write_cmd(0xBB); /* VCOMS: 公共电极电压 */
    lcd_write_data(0x2D);

    lcd_write_cmd(0xC0); /* LCMCTRL: LCM 控制 */
    lcd_write_data(0x2C);

    lcd_write_cmd(0xC2); /* VDVVRHEN: VDV/VRH 使能 */
    lcd_write_data(0x01);

    lcd_write_cmd(0xC3); /* VRHS: 正向电压设置 */
    lcd_write_data(0x15);

    lcd_write_cmd(0xC4); /* VDVS: VDV 电压设置 */
    lcd_write_data(0x20);

    lcd_write_cmd(0xC6); /* FRCTRL2: 刷新率 60Hz */
    lcd_write_data(0x0F);

    lcd_write_cmd(0xD0); /* PWCTRL1: 内部电源电压控制 */
    lcd_write_data(0xA4);
    lcd_write_data(0xA1);

    lcd_write_cmd(0xD6);
    lcd_write_data(0xA1);

    lcd_write_cmd(0xE0); /* PVGAMCTRL: 正极性伽马校正 */
    lcd_write_data(0x70);
    lcd_write_data(0x05);
    lcd_write_data(0x0A);
    lcd_write_data(0x0B);
    lcd_write_data(0x0A);
    lcd_write_data(0x27);
    lcd_write_data(0x2F);
    lcd_write_data(0x44);
    lcd_write_data(0x47);
    lcd_write_data(0x37);
    lcd_write_data(0x14);
    lcd_write_data(0x14);
    lcd_write_data(0x29);
    lcd_write_data(0x2F);

    lcd_write_cmd(0xE1); /* NVGAMCTRL: 负极性伽马校正 */
    lcd_write_data(0x70);
    lcd_write_data(0x07);
    lcd_write_data(0x0C);
    lcd_write_data(0x08);
    lcd_write_data(0x08);
    lcd_write_data(0x04);
    lcd_write_data(0x2F);
    lcd_write_data(0x33);
    lcd_write_data(0x46);
    lcd_write_data(0x18);
    lcd_write_data(0x15);
    lcd_write_data(0x15);
    lcd_write_data(0x2B);
    lcd_write_data(0x2D);

#ifdef CONFIG_LCD_INVERT_COLOR
    lcd_write_cmd(0x21); /* INVON: IPS 屏通常需要开启反色 */
#else
    lcd_write_cmd(0x20); /* INVOFF */
#endif
    lcd_write_cmd(0x29); /* DISPON: 开启显示 */

    ESP_LOGI(TAG, "ST7789 240x240 初始化完成 (SPI%d @ %d MHz, MADCTL=0x%02X)",
             CONFIG_LCD_SPI_HOST_NUM + 1, CONFIG_LCD_PIXEL_CLOCK_MHZ, madctl);
    return ESP_OK;
}

uint16_t *lcd_get_framebuffer(void)
{
    return s_framebuffer;
}

esp_err_t lcd_flush(void)
{
    lcd_set_window(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1);
    gpio_set_level(CONFIG_LCD_PIN_DC, 1);

    /* 分块发送整屏 115200 字节数据，与 16_SPILCD 稳定传输方式一致 */
    const uint8_t *ptr = (const uint8_t *)s_framebuffer;
    size_t remaining = (size_t)LCD_WIDTH * LCD_HEIGHT * sizeof(uint16_t);
    while (remaining > 0) {
        size_t chunk = (remaining > LCD_FLUSH_CHUNK_BYTES) ? LCD_FLUSH_CHUNK_BYTES : remaining;
        spi2_write_data(ptr, chunk);
        ptr += chunk;
        remaining -= chunk;
    }
    return ESP_OK;
}
