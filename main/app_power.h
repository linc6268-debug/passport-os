// main/app_power.h —— 电量读取（CW2017）的最小封装。
//
// 与 BSP 的关系：只调用 bsp_battery_init/soc/mv，不直接碰 I2C。
// 调用约束：所有函数都在低频维护任务里调用；app_power_init() 可能阻塞至 5 秒
// （CW2017 首次 SOC 计算的官方就绪等待），不得在 UI 任务或按键路径调用。
#pragma once

#include <stdbool.h>

#include "esp_err.h"

// 初始化电量计。返回 ESP_ERR_NOT_FOUND 表示芯片不应答，ESP_ERR_TIMEOUT 表示
// 软降级（句柄保留，运行期读数仍可用）。两种情况都不影响其他功能。
esp_err_t app_power_init(void);

// 读取一次并更新缓存；读数变化时打印一行日志。
void app_power_poll(void);

// 最近一次读数；-1 表示不可用。未调用 poll 前返回 -1。
int app_power_soc(void);
int app_power_mv(void);
