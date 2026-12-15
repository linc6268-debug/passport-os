// main/svc_config.h —— 系统配置持久化（NVS）。
//
// 职责边界：
//   - 唯一允许读写的配置入口；应用层不得自行 nvs_open 系统配置；
//   - 统一 namespace、默认值、范围、版本；缺失/非法值一律回落默认；
//   - 只有"值真的变了"才写 Flash，不做周期写入。
//
// 降级策略：
//   NVS 初始化失败（含需要格式化）时**不自动擦除分区**：记录错误，内存里用默认值继续跑，
//   所有 set 只改内存不落盘。这样设备仍能启动，用户数据也保住了。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

// 配置结构版本。改动字段语义或默认值时 +1：旧版本会被整体重置为默认值（并记录日志）。
#define SVC_CONFIG_VERSION 1

// 当前阶段真正被使用的配置项。新增字段时同时改 DESC 表与这里。
typedef enum {
    SVC_CFG_EPOCH = 0,    // 最近一次落盘的日历时间（Unix 秒）
    SVC_CFG_TIME_VALID,   // 1 = 该时间来自一次真实校时；0 = 从未校时
    SVC_CFG_TZ_MIN,       // 时区偏移，分钟，东正西负（480 = UTC+8）
    SVC_CFG_BRIGHT,       // 背光亮度 10–100（P2.4 起由 svc_power 消费）
    SVC_CFG_AUTO_OFF_S,   // 自动熄屏秒数；0 = 永不（P2.5 起由 svc_power 消费）
    SVC_CFG_COUNT
} svc_cfg_key_t;

// 打开 NVS 并加载配置。返回 ESP_OK 表示持久化可用；
// 返回其他值时配置仍可读（默认值），但不会写盘。
esp_err_t svc_config_init(void);

// 持久化是否可用（false = 本次运行只在内存里改配置）。
bool svc_config_ready(void);

// 读取当前值（已夹到合法范围）。key 越界返回 0。
int64_t svc_config_get(svc_cfg_key_t key);

// 写入：先夹到合法范围，与当前值相同则直接返回（不产生 Flash 写入）。
esp_err_t svc_config_set(svc_cfg_key_t key, int64_t value);

// 写入计数：真正落盘的次数 / 因"值未变"被跳过的次数。
// 只用于验证"同值不写"，不参与业务判断。
uint32_t svc_config_write_count(void);
uint32_t svc_config_noop_count(void);
