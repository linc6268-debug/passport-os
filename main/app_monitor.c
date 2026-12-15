// main/app_monitor.c
#include "app_monitor.h"

#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "mon";

// "低内存"提示阈值：32 KB 连续块。
// 依据：LVGL 单帧绘制缓冲已在初始化时固定分配（240x40x2 = 19.2 KB），
// 运行期新建页面对象需要小片分配；最大连续块低于 32 KB 时，一次建页 + 字体缓存
// 就可能失败。该值只是提示线，不是验收门槛（验收看趋势与是否持续下降）。
#define APP_MON_LOW_LARGEST_KB 32

// 内部 RAM 的 8bit 可分配区域是 LVGL 对象、任务栈、音频缓冲的实际来源。
#define APP_MON_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)

void app_monitor_sample(app_memory_t *out)
{
    if (!out) return;
    out->free_bytes = heap_caps_get_free_size(APP_MON_CAPS);
    out->largest_bytes = heap_caps_get_largest_free_block(APP_MON_CAPS);
    out->min_free_bytes = heap_caps_get_minimum_free_size(APP_MON_CAPS);
}

bool app_monitor_is_low(const app_memory_t *mem)
{
    if (!mem) return false;
    return mem->largest_bytes < (uint32_t)APP_MON_LOW_LARGEST_KB * 1024U;
}

// 以 0.1 KB 精度打印，避免整数 KB 掩盖缓慢下降（1 KB/小时级别的泄漏）。
static uint32_t tenth_kb(uint32_t bytes)
{
    return (uint32_t)(((uint64_t)bytes * 10U) / 1024U);
}

void app_monitor_log(const app_memory_t *mem)
{
    if (!mem) return;
    const uint32_t free_x10 = tenth_kb(mem->free_bytes);
    const uint32_t largest_x10 = tenth_kb(mem->largest_bytes);
    const uint32_t min_x10 = tenth_kb(mem->min_free_bytes);

    if (app_monitor_is_low(mem)) {
        ESP_LOGW(TAG, "[MEM] free=%lu.%luKB largest=%lu.%luKB min=%lu.%luKB LOW",
                 (unsigned long)(free_x10 / 10), (unsigned long)(free_x10 % 10),
                 (unsigned long)(largest_x10 / 10), (unsigned long)(largest_x10 % 10),
                 (unsigned long)(min_x10 / 10), (unsigned long)(min_x10 % 10));
    } else {
        ESP_LOGI(TAG, "[MEM] free=%lu.%luKB largest=%lu.%luKB min=%lu.%luKB",
                 (unsigned long)(free_x10 / 10), (unsigned long)(free_x10 % 10),
                 (unsigned long)(largest_x10 / 10), (unsigned long)(largest_x10 % 10),
                 (unsigned long)(min_x10 / 10), (unsigned long)(min_x10 % 10));
    }
}
