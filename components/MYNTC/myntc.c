/**
 * ============================================================
 * 文件名  : myntc.c
 * 功  能  : SNTP 网络时间同步实现（参考 24_NTCTime）
 * ============================================================
 */
#include "myntc.h"

#include <stdlib.h>
#include <time.h>
#include "esp_log.h"
#include "esp_sntp.h"

static const char *TAG = "myntc";

void myntc_init(void)
{
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "cn.pool.ntp.org");
    esp_sntp_setservername(2, "ntp1.aliyun.com");

    esp_sntp_init();

    setenv("TZ", "CST-8", 1);
    tzset();

    ESP_LOGI(TAG, "SNTP 授时服务已启动（时区 CST-8）");
}
