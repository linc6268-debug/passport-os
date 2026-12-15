// main/app_power.c
#include "app_power.h"

#include "bsp_battery.h"

#include "esp_log.h"

static const char *TAG = "power";

static int s_soc = -1;      // 最近一次 SOC，-1 = 不可用
static int s_mv = -1;       // 最近一次电压，-1 = 不可用

esp_err_t app_power_init(void)
{
    const esp_err_t err = bsp_battery_init();
    switch (err) {
    case ESP_OK:
        ESP_LOGI(TAG, "CW2017 就绪");
        break;
    case ESP_ERR_NOT_FOUND:
        ESP_LOGW(TAG, "CW2017 未应答，电量显示将退化为 --（其他功能不受影响）");
        break;
    case ESP_ERR_TIMEOUT:
        ESP_LOGW(TAG, "CW2017 首次 SOC 未就绪（软降级），继续读取芯片当前值");
        break;
    default:
        ESP_LOGW(TAG, "CW2017 初始化失败：%s", esp_err_to_name(err));
        break;
    }
    return err;
}

void app_power_poll(void)
{
    const int soc = bsp_battery_soc();
    const int mv = bsp_battery_mv();

    // 只在变化时打印，避免 10 秒一条的日志噪声；SOC 抖动由硬件决定，不在软件平滑。
    if (soc != s_soc || mv != s_mv) {
        if (soc < 0 || s_soc < 0) {
            ESP_LOGI(TAG, "SOC=%d%%  VBAT=%d mV", soc, mv);
        } else {
            ESP_LOGI(TAG, "SOC=%d%% (%+d)  VBAT=%d mV (%+d)",
                     soc, soc - s_soc, mv, mv - s_mv);
        }
    }
    s_soc = soc;
    s_mv = mv;
}

int app_power_soc(void)
{
    return s_soc;
}

int app_power_mv(void)
{
    return s_mv;
}
