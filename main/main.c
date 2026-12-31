/**
 * ============================================================
 * 文件名  : main.c
 * 功  能  : ESP32-S3 240x240 ST7789 LCD 侧视水草鱼缸动画主程序入口
 * 流  程  : app_main → lcd_init() 初始化屏幕 → fish_anim_init() 初始化侧视场景
 *           → 主循环按帧间隔更新水波、水草、双鱼与蝠鲼状态并分块 DMA 刷屏
 * ============================================================
 */
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "fish_anim.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lcd.h"
#include "myntc.h"
#include "nvs_flash.h"
#include "wifi_ui.h"
#include "wifista.h"

static const char *TAG = "app_main";

/** 背景隐约时钟显示开关：1=显示，0=隐藏 */
#define SHOW_CLOCK_BG       1

/** 背景时钟字体样式选择：
 *  0 = 极简圆润无衬线（Apple Watch 风格）
 *  1 = 古典优雅衬线（艺术表盘感）
 *  2 = 发光微圆点阵（精致点阵风）
 *  3 = 极简细线七段（现代科技风） */
#define CLOCK_FONT_STYLE    3

void app_main(void)
{
    ESP_LOGI(TAG, "启动 ESP32-S3 240x240 LCD 侧视水草鱼缸动画");

    /* 1. 初始化 NVS（WiFi 驱动依赖） */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* 2. 初始化 SPI 总线、ST7789 液晶屏与内部 DMA 帧缓冲 */
    ESP_ERROR_CHECK(lcd_init());

    /* 3. 初始化 WiFi（若未配网则开启 SoftAP 配网热点 FISH_LCD_SETUP） */
#if SHOW_CLOCK_BG
    wifista_init();

    /* 开机配网引导页：未联网成功前显示手机配网提示与 URL 二维码 */
    int last_state = -1;
    while (!wifista_is_connected()) {
        int cur_state = (int)wifista_get_state();
        if (cur_state != last_state) {
            uint16_t *fb = lcd_get_framebuffer();
            wifi_ui_render(fb,
                           wifista_get_ap_ssid(),
                           wifista_get_config_url(),
                           cur_state == WIFI_STATE_CONNECTING);
            ESP_ERROR_CHECK(lcd_flush());
            last_state = cur_state;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    /* 配网/联网成功后启动 NTP 网络时间同步 */
    myntc_init();
#endif

    /* 4. 初始化侧视水缸场景（沙壤、水草、红鱼、海马、小丑鱼、蝠鲼、水母与气泡） */
    fish_anim_init();
    fish_anim_set_clock_visible(SHOW_CLOCK_BG);
    fish_anim_set_clock_font(CLOCK_FONT_STYLE);

    int64_t prev_us = esp_timer_get_time();

    /* 3. 主动画循环：计算帧间隔 dt_sec → 渲染整帧 → 分块 DMA 刷屏 */
    while (1) {
        int64_t now_us = esp_timer_get_time();
        float dt_sec = (float)(now_us - prev_us) / 1000000.0f;
        prev_us = now_us;

        uint16_t *fb = lcd_get_framebuffer();
        fish_anim_update_and_render(fb, dt_sec);
        ESP_ERROR_CHECK(lcd_flush());

        /* 短暂让出 1 个 tick (1ms)，保证 FreeRTOS 空闲任务与看门狗正常调度 */
        vTaskDelay(1);
    }
}
