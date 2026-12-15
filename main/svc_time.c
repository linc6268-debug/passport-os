// main/svc_time.c —— 时间服务实现。
//
// 只用标准接口：settimeofday / time / localtime_r / strftime / setenv+tzset / esp_timer_get_time。
// 不自己维护 base_epoch 偏移，避免和 IDF 的 RTC 计时重复计一遍。
#include "svc_time.h"

#include "svc_config.h"

#include "esp_log.h"
#include "esp_timer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

static const char *TAG = "time";

// 中文界面（P2.4）：星期名固定表，不依赖 locale。
static const char *const WEEKDAY[7] = {
    "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六",
};

static bool s_set;              // 是否已有可信时间
static int64_t s_last_saved;    // 上次落盘的 epoch
static int s_tz_min;            // 当前生效的时区（分钟）

// 固定偏移时区，不支持夏令时。POSIX 的偏移是"西正东负"，所以要取反。
static void apply_tz(int tz_min)
{
    char tz[16];
    const int abs_min = (tz_min < 0) ? -tz_min : tz_min;

    if (tz_min == 0) {
        snprintf(tz, sizeof(tz), "UTC0");
    } else {
        snprintf(tz, sizeof(tz), "UTC%c%d:%02d", (tz_min > 0) ? '-' : '+', abs_min / 60, abs_min % 60);
    }

    setenv("TZ", tz, 1);
    tzset();
    s_tz_min = tz_min;
    ESP_LOGI(TAG, "时区 %+d 分钟 -> TZ=%s", tz_min, tz);
}

static bool format_at(int64_t epoch, const char *pattern, char *buf, size_t size)
{
    const time_t t = (time_t)epoch;
    struct tm tm_buf;
    if (localtime_r(&t, &tm_buf) == NULL) {
        return false;
    }
    return strftime(buf, size, pattern, &tm_buf) > 0;
}

static int weekday_at(int64_t epoch)
{
    const time_t t = (time_t)epoch;
    struct tm tm_buf;
    if (localtime_r(&t, &tm_buf) == NULL) {
        return -1;
    }
    return tm_buf.tm_wday;
}

bool svc_time_init(void)
{
    apply_tz((int)svc_config_get(SVC_CFG_TZ_MIN));

    const int64_t stored = svc_config_get(SVC_CFG_EPOCH);
    const bool stored_valid = svc_config_get(SVC_CFG_TIME_VALID) != 0;
    const bool stored_in_range = (stored >= SVC_TIME_MIN_EPOCH) && (stored <= SVC_TIME_MAX_EPOCH);

    // 先看"当前时基"是否已经可用。
    // 深睡唤醒与软件重启后 RTC 仍在走时，time() 已经给出真实时间；此时若用 NVS 里的
    // epoch（最多老一小时）去 settimeofday，等于每次重启都把时钟往回拨。所以先信 live。
    const int64_t live = (int64_t)time(NULL);
    if (live >= SVC_TIME_MIN_EPOCH && live <= SVC_TIME_MAX_EPOCH) {
        s_set = true;
        if (stored_valid && stored >= live) {
            s_last_saved = stored;      // NVS 反而更新，按周期写即可
        } else {
            // NVS 落后（或压根没写过）：尽快补一次，给断电兜底
            s_last_saved = live - SVC_TIME_PERSIST_PERIOD_S;
        }
        ESP_LOGI(TAG, "时基仍有效，沿用当前时间：epoch=%lld（NVS 记录 %lld）",
                 (long long)live, (long long)stored);
        return true;
    }

    // 冷启动（断电 / EN 复位）：RTC 域已清零，只能用 NVS 里的最后记录。
    if (stored_valid && stored_in_range) {
        struct timeval tv = { .tv_sec = (time_t)stored, .tv_usec = 0 };
        if (settimeofday(&tv, NULL) == 0) {
            s_set = true;
            s_last_saved = stored;
            ESP_LOGI(TAG, "冷启动，从配置恢复时间：epoch=%lld（断电期间流逝未知）",
                     (long long)stored);
            return true;
        }
        ESP_LOGE(TAG, "恢复时间失败：settimeofday 返回错误");
    }

    s_set = false;
    ESP_LOGW(TAG, "尚无有效时间：界面显示 --:--，等待校时");
    return false;
}

bool svc_time_is_set(void)
{
    return s_set;
}

void svc_time_set_epoch(int64_t epoch)
{
    if (epoch < SVC_TIME_MIN_EPOCH || epoch > SVC_TIME_MAX_EPOCH) {
        ESP_LOGE(TAG, "拒绝校时：%lld 超出合理范围", (long long)epoch);
        return;
    }

    struct timeval tv = { .tv_sec = (time_t)epoch, .tv_usec = 0 };
    if (settimeofday(&tv, NULL) != 0) {
        ESP_LOGE(TAG, "settimeofday 失败，校时未生效");
        return;
    }

    s_set = true;
    // 先标记 valid 再写 epoch：断电时最坏只是"标记有效但时间略旧"，不会留下"有效却没时间"。
    (void)svc_config_set(SVC_CFG_TIME_VALID, 1);
    if (svc_config_set(SVC_CFG_EPOCH, epoch) == ESP_OK) {
        s_last_saved = epoch;
    }
    ESP_LOGI(TAG, "校时完成：epoch=%lld", (long long)epoch);
}

int64_t svc_time_now(void)
{
    if (!s_set) {
        return -1;
    }
    return (int64_t)time(NULL);
}

int64_t svc_time_monotonic_ms(void)
{
    return (int64_t)(esp_timer_get_time() / 1000);
}

bool svc_time_format_time(char *buf, size_t size)
{
    if (!s_set || !buf || size == 0) {
        return false;
    }
    return format_at((int64_t)time(NULL), "%H:%M", buf, size);
}

bool svc_time_format(char *buf, size_t size, const char *pattern)
{
    if (!s_set || !buf || size == 0 || !pattern) {
        return false;
    }
    return format_at((int64_t)time(NULL), pattern, buf, size);
}

const char *svc_time_weekday(void)
{
    if (!s_set) {
        return NULL;
    }
    const int wday = weekday_at((int64_t)time(NULL));
    return (wday >= 0 && wday < 7) ? WEEKDAY[wday] : NULL;
}

void svc_time_tick(void)
{
    if (!s_set) {
        return;
    }
    const int64_t now = (int64_t)time(NULL);
    if (now - s_last_saved < SVC_TIME_PERSIST_PERIOD_S) {
        return;
    }
    if (svc_config_set(SVC_CFG_EPOCH, now) == ESP_OK) {
        s_last_saved = now;
        ESP_LOGD(TAG, "日历时间已落盘：%lld", (long long)now);
    }
}

int svc_time_tz_min(void)
{
    return s_tz_min;
}

void svc_time_set_tz(int tz_min, bool persist)
{
    apply_tz(tz_min);
    if (persist) {
        (void)svc_config_set(SVC_CFG_TZ_MIN, tz_min);
    }
}

void svc_time_format_tz(char *buf, size_t size, int tz_min)
{
    if (!buf || size == 0) {
        return;
    }
    if (tz_min == 0) {
        snprintf(buf, size, "UTC0");
        return;
    }
    const int abs_min = (tz_min < 0) ? -tz_min : tz_min;
    if (abs_min % 60 == 0) {
        snprintf(buf, size, "UTC%c%d", (tz_min > 0) ? '+' : '-', abs_min / 60);
    } else {
        snprintf(buf, size, "UTC%c%d:%02d", (tz_min > 0) ? '+' : '-',
                 abs_min / 60, abs_min % 60);
    }
}

int svc_time_days_in_month(int year, int month)
{
    static const uint8_t DAYS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2) {
        const bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
        return leap ? 29 : 28;
    }
    return DAYS[month - 1];
}

bool svc_time_fields_valid(int year, int month, int day, int hour, int minute)
{
    if (year < SVC_TIME_YEAR_MIN || year > SVC_TIME_YEAR_MAX) {
        return false;
    }
    if (month < 1 || month > 12 || hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return false;
    }
    const int days = svc_time_days_in_month(year, month);
    return day >= 1 && day <= days;
}

bool svc_time_get_fields(int *year, int *month, int *day, int *hour, int *minute)
{
    if (!s_set) {
        return false;
    }
    const time_t now = time(NULL);
    struct tm tm_buf;
    if (localtime_r(&now, &tm_buf) == NULL) {
        return false;
    }
    if (year) { *year = tm_buf.tm_year + 1900; }
    if (month) { *month = tm_buf.tm_mon + 1; }
    if (day) { *day = tm_buf.tm_mday; }
    if (hour) { *hour = tm_buf.tm_hour; }
    if (minute) { *minute = tm_buf.tm_min; }
    return true;
}

bool svc_time_set_fields(int year, int month, int day, int hour, int minute)
{
    if (!svc_time_fields_valid(year, month, day, hour, minute)) {
        ESP_LOGW(TAG, "拒绝校时：字段非法 %04d-%02d-%02d %02d:%02d", year, month, day, hour, minute);
        return false;
    }

    // 本地字段 → UTC：mktime 按当前 TZ 解释 struct tm，返回的 time_t 本身就是 UTC。
    // 不自己算时区偏移，避免与 apply_tz() 的规则各写一遍。
    struct tm tm_buf;
    memset(&tm_buf, 0, sizeof(tm_buf));
    tm_buf.tm_year = year - 1900;
    tm_buf.tm_mon = month - 1;
    tm_buf.tm_mday = day;
    tm_buf.tm_hour = hour;
    tm_buf.tm_min = minute;
    tm_buf.tm_sec = 0;
    tm_buf.tm_isdst = 0;        // 固定偏移时区，没有夏令时

    const time_t epoch = mktime(&tm_buf);
    if (epoch == (time_t)-1) {
        ESP_LOGE(TAG, "mktime 失败：%04d-%02d-%02d %02d:%02d", year, month, day, hour, minute);
        return false;
    }

    if ((int64_t)epoch < SVC_TIME_MIN_EPOCH || (int64_t)epoch > SVC_TIME_MAX_EPOCH) {
        ESP_LOGW(TAG, "拒绝校时：换算结果 %lld 超出合理范围", (long long)epoch);
        return false;
    }

    svc_time_set_epoch((int64_t)epoch);
    return true;
}

// ---------------------------------------------------------------------------
// 自检：固定几个时刻，校验时区换算与进位。失败返回 false，由 main 打日志。
// 会临时改动 TZ，结束时恢复为配置值。
// ---------------------------------------------------------------------------
typedef struct {
    int64_t epoch;
    const char *time_hm;
    const char *date;
    const char *wday;
} time_case_t;

static bool run_cases(const time_case_t *cases, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        char hm[8] = { 0 };
        char date[16] = { 0 };
        if (!format_at(cases[i].epoch, "%H:%M", hm, sizeof(hm)) ||
            !format_at(cases[i].epoch, "%Y-%m-%d", date, sizeof(date))) {
            return false;
        }
        const int wday = weekday_at(cases[i].epoch);
        if (strcmp(hm, cases[i].time_hm) != 0 || strcmp(date, cases[i].date) != 0 ||
            wday < 0 || strcmp(WEEKDAY[wday], cases[i].wday) != 0) {
            ESP_LOGE(TAG, "自检失败 @%lld: 得到 %s %s %s，期望 %s %s %s",
                     (long long)cases[i].epoch, date, hm,
                     (wday >= 0 && wday < 7) ? WEEKDAY[wday] : "?",
                     cases[i].date, cases[i].time_hm, cases[i].wday);
            return false;
        }
    }
    return true;
}

bool svc_time_selftest(void)
{
    // UTC+8：分钟进位、小时进位、跨日、跨年、闰日、闰日次日
    static const time_case_t UTC8[] = {
        // 基准 1700000000 = 2023-11-15 06:13:20 +08（注意秒数不是 :00）
        { 1700000000, "06:13", "2023-11-15", "星期三" },
        { 1700000039, "06:13", "2023-11-15", "星期三" },   // 06:13:59
        { 1700000040, "06:14", "2023-11-15", "星期三" },   // 06:14:00 秒->分进位
        { 1700002800, "07:00", "2023-11-15", "星期三" },   // +46:40 分->时进位
        { 1700003600, "07:13", "2023-11-15", "星期三" },   // 整小时
        { 1700064000, "00:00", "2023-11-16", "星期四" },   // 跨日
        { 1704067200, "08:00", "2024-01-01", "星期一" },   // 跨年
        { 1709136000, "00:00", "2024-02-29", "星期四" },   // 闰日
        { 1709222400, "00:00", "2024-03-01", "星期五" },   // 闰日次日
    };
    // UTC：验证时区真的生效（同一 epoch 差 8 小时）
    static const time_case_t UTC0[] = {
        { 1700000000, "22:13", "2023-11-14", "星期二" },
    };

    const int saved_tz = (int)svc_config_get(SVC_CFG_TZ_MIN);
    bool ok = true;

    apply_tz(480);
    ok = run_cases(UTC8, sizeof(UTC8) / sizeof(UTC8[0])) && ok;
    apply_tz(0);
    ok = run_cases(UTC0, sizeof(UTC0) / sizeof(UTC0[0])) && ok;
    apply_tz(saved_tz);

    return ok;
}
