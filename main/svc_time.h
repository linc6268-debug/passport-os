// main/svc_time.h —— 时间服务（标准库的轻量封装，不自己造时间基）。
//
// 两种时间，用途严格分开：
//   - 日历时间（wall clock）：桌面时间/日期、闹钟、定时。由 `time()` / `settimeofday()` 提供；
//   - 单调时间：秒表、超时、经过时间。由 `svc_time_monotonic_ms()`（esp_timer）提供，
//     不受校时跳变影响，也不跨重启。
//
// 底层事实（ESP-IDF 5.5.3，本工程 sdkconfig）：
//   CONFIG_NEWLIB_TIME_SYSCALL_USE_RTC_HRT=y → time() 由 RTC + systimer 共同计时，
//   settimeofday() 把基准写进 RTC_BOOT_TIME 寄存器。因此：
//     · 深睡唤醒：时间连续（RTC 计数不停）；
//     · 软件重启：时间连续（RTC 域不断电）；
//     · 断电 / EN 复位：RTC 域清零 → 需要 NVS 恢复（本模块每小时落盘一次）。
//
// 未校时（从未 set 过、且 NVS 里没有有效值）时 is_set 为 false，格式化函数返回 false，
// 调用方显示 --:--。绝不用编译时间或固定日期冒充真实时间。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// 合理时间下限：2023-11-14 22:13:20 UTC。更早的时间视为"未校时"。
#define SVC_TIME_MIN_EPOCH 1700000000LL
// 上限：2100-01-01。
#define SVC_TIME_MAX_EPOCH 4102444800LL
// 手动校时可接受的年份范围（与上/下限大致对齐，留出时区换算余量）。
#define SVC_TIME_YEAR_MIN 2024
#define SVC_TIME_YEAR_MAX 2099
// 日历时间落盘周期（秒）。断电后最多丢失这么久，换来每小时最多一次 Flash 写入。
#define SVC_TIME_PERSIST_PERIOD_S 3600

// 初始化：应用时区、从配置恢复时间。返回 true 表示已有可用时间。
bool svc_time_init(void);

// 是否已有可信时间（一次真实校时、或从 NVS 恢复过）。
bool svc_time_is_set(void);

// 统一校时入口：未来 BLE / 手动 / NTP 都走这里。
// 会立即生效并落盘（含 valid 标记）。超出合理范围则忽略并记录日志。
void svc_time_set_epoch(int64_t epoch);

// 当前日历时间（Unix 秒）；未校时返回 -1。
int64_t svc_time_now(void);

// 单调时间（毫秒，自启动）。用于测速、超时、经过时间，不可用于显示日期。
int64_t svc_time_monotonic_ms(void);

// 格式化："HH:MM"。未校时返回 false，缓冲区内容不变。
bool svc_time_format_time(char *buf, size_t size);

// 按 strftime 格式自由格式化（如 "%Y年%m月%d日"）。未校时返回 false。
bool svc_time_format(char *buf, size_t size, const char *pattern);

// 星期缩写（"MON"…"SUN"）；未校时返回 NULL。
// 用固定英文表而不是 strftime("%a")，避免依赖 locale。
const char *svc_time_weekday(void);

// ---------------------------------------------------------------------------
// 时区（固定偏移，不含夏令时）
// ---------------------------------------------------------------------------
// 当前生效的时区偏移（分钟，东正西负）。
int svc_time_tz_min(void);

// 应用时区。persist=true 时同时写入配置（用户确认）；false 时只改显示（编辑预览）。
// 只影响本地时间的呈现，**不改变 UTC 时间戳**。
void svc_time_set_tz(int tz_min, bool persist);

// 把偏移格式化成 "UTC+8" / "UTC+5:30" / "UTC-3" / "UTC0"。供设置页显示。
void svc_time_format_tz(char *buf, size_t size, int tz_min);

// ---------------------------------------------------------------------------
// 日期时间字段（供设置页做手动校时）
// ---------------------------------------------------------------------------
// 某年某月的天数（含闰年规则）。月份非法返回 0。
int svc_time_days_in_month(int year, int month);

// 取当前本地时间字段；未校时返回 false（输出参数不变）。
bool svc_time_get_fields(int *year, int *month, int *day, int *hour, int *minute);

// 校验本地时间字段是否合法（年份 2024–2099、月份、当月天数、时分）。
bool svc_time_fields_valid(int year, int month, int day, int hour, int minute);

// 用本地时间字段校时：内部换算成本地→UTC 再走 svc_time_set_epoch()。
// 字段非法或换算结果超出合理范围时返回 false，且不改变系统时间。
bool svc_time_set_fields(int year, int month, int day, int hour, int minute);

// 由低频维护任务调用（10s 一次）：到周期就把日历时间落盘。未校时时什么都不做。
void svc_time_tick(void);

// 自检：校验时区换算与分钟/小时/日期/闰日进位。目标机启动时跑一次。
bool svc_time_selftest(void);
