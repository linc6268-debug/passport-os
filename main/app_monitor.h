// main/app_monitor.h —— 基础堆监控（不启用 FreeRTOS Trace Facility）。
//
// 只用 ESP-IDF 现有的 heap_caps 查询接口，避免为统计引入额外 RAM/Flash 开销。
// 关注点：当前 free 与当前 largest（连续块），历史最小值仅作为辅助信息打印。
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t free_bytes;      // 内部 8bit 可分配堆总量
    uint32_t largest_bytes;   // 当前最大连续可分配块
    uint32_t min_free_bytes;  // 启动以来最小值（辅助信息）
} app_memory_t;

// 采样一次当前堆状态。
void app_monitor_sample(app_memory_t *out);

// 是否低于"低内存"提示阈值（只用于日志与屏幕提示，不触发自动暂停）。
bool app_monitor_is_low(const app_memory_t *mem);

// 打印一行 [MEM] 日志。
void app_monitor_log(const app_memory_t *mem);
