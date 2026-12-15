// main/svc_config.c —— NVS 配置实现。
//
// 落盘策略：只有"内存值 != 新值"时才 nvs_set + commit。没有周期性写入，
// 时间戳的定期落盘由 svc_time 决定（每小时一次），不在这里。
#include "svc_config.h"

#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "cfg";

#define SVC_CFG_NAMESPACE "pos"
#define SVC_CFG_KEY_VERSION "ver"
#define SVC_CFG_KEY_PREFIX "k"   // 配置项键名 = "k" + 枚举序号，避免枚举改名动到 NVS

// Unix 2100-01-01：超出即视为非法时间戳。
#define SVC_CFG_EPOCH_MAX 4102444800LL

typedef struct {
    const char *name;    // 仅日志用
    int64_t def;
    int64_t min;
    int64_t max;
} cfg_desc_t;

// 默认值的依据：
//   EPOCH 0 / TIME_VALID 0 —— 从未校时必须显示 --:--，不能用编译时间或固定日期冒充；
//   TZ_MIN 480 —— 中国大陆（UTC+8）。P2.5 起可在设置里改。
//   BRIGHT 80 / 10–100 —— 下限抬到 10%，避免误设 0 造成"黑屏看不出是否死机"。
//   AUTO_OFF 30 —— 与 P2.4 的常量一致，保证升级后行为不变。
static const cfg_desc_t DESC[SVC_CFG_COUNT] = {
    [SVC_CFG_EPOCH]      = { "epoch",      0, 0,        SVC_CFG_EPOCH_MAX },
    [SVC_CFG_TIME_VALID] = { "time_valid", 0, 0,        1 },
    [SVC_CFG_TZ_MIN]     = { "tz_min",   480, -720,     840 },
    [SVC_CFG_BRIGHT]     = { "bright",    80, 10,       100 },
    [SVC_CFG_AUTO_OFF_S] = { "auto_off_s", 30, 0,       3600 },
};

static nvs_handle_t s_nvs;
static bool s_ready;
static uint32_t s_writes;        // 真正 nvs_set+commit 的次数
static uint32_t s_noops;         // 值未变、直接返回的次数
static int64_t s_value[SVC_CFG_COUNT];

static int64_t clamp_to(const cfg_desc_t *d, int64_t v)
{
    if (v < d->min) {
        return d->min;
    }
    if (v > d->max) {
        return d->max;
    }
    return v;
}

static bool key_valid(svc_cfg_key_t key)
{
    return (int)key >= 0 && key < SVC_CFG_COUNT;
}

static void load_defaults(void)
{
    for (int i = 0; i < SVC_CFG_COUNT; ++i) {
        s_value[i] = DESC[i].def;
    }
}

// 逐项读取；缺失或越界一律落回默认值，并在日志里点出来。
static void load_values(void)
{
    for (int i = 0; i < SVC_CFG_COUNT; ++i) {
        char key[8];
        snprintf(key, sizeof(key), "%s%d", SVC_CFG_KEY_PREFIX, i);

        int64_t raw = 0;
        const esp_err_t err = nvs_get_i64(s_nvs, key, &raw);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            s_value[i] = DESC[i].def;
            continue;
        }
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "读取 %s 失败（%s），用默认值", DESC[i].name, esp_err_to_name(err));
            s_value[i] = DESC[i].def;
            continue;
        }
        s_value[i] = clamp_to(&DESC[i], raw);
        if (s_value[i] != raw) {
            ESP_LOGW(TAG, "%s=%lld 越界，夹到 %lld", DESC[i].name, (long long)raw,
                     (long long)s_value[i]);
        }
    }
}

static esp_err_t write_value(svc_cfg_key_t key, int64_t value)
{
    char name[8];
    snprintf(name, sizeof(name), "%s%d", SVC_CFG_KEY_PREFIX, (int)key);

    const esp_err_t err = nvs_set_i64(s_nvs, name, value);
    if (err != ESP_OK) {
        return err;
    }
    return nvs_commit(s_nvs);
}

// 版本不一致时整体重置。只在"读到旧版本/没有版本"时发生，不是常规路径。
static void reset_all_for_new_version(void)
{
    load_defaults();
    for (int i = 0; i < SVC_CFG_COUNT; ++i) {
        if (write_value((svc_cfg_key_t)i, s_value[i]) != ESP_OK) {
            ESP_LOGW(TAG, "写入默认值失败（NVS 只读？）");
            break;
        }
    }
    (void)nvs_set_u32(s_nvs, SVC_CFG_KEY_VERSION, SVC_CONFIG_VERSION);
    (void)nvs_commit(s_nvs);
    ESP_LOGW(TAG, "配置版本升级：已重置为默认值（version=%d）", SVC_CONFIG_VERSION);
}

esp_err_t svc_config_init(void)
{
    load_defaults();
    s_ready = false;

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        // 按策略不擦除：擦掉会连用户数据一起丢，且无法回滚。
        ESP_LOGE(TAG, "NVS 状态异常（%s），不自动擦除；配置降级为默认值且不落盘",
                 esp_err_to_name(err));
        return err;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init 失败：%s；配置降级为默认值且不落盘",
                 esp_err_to_name(err));
        return err;
    }

    err = nvs_open(SVC_CFG_NAMESPACE, NVS_READWRITE, &s_nvs);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "打开 namespace '%s' 失败：%s", SVC_CFG_NAMESPACE, esp_err_to_name(err));
        return err;
    }

    uint32_t ver = 0;
    const esp_err_t ver_err = nvs_get_u32(s_nvs, SVC_CFG_KEY_VERSION, &ver);
    if (ver_err == ESP_ERR_NOT_FOUND) {
        ESP_LOGI(TAG, "首次启动：写入默认配置");
        s_ready = true;
        reset_all_for_new_version();
    } else if (ver_err != ESP_OK || ver != SVC_CONFIG_VERSION) {
        ESP_LOGW(TAG, "配置版本 %u -> %d", (unsigned)ver, SVC_CONFIG_VERSION);
        s_ready = true;
        reset_all_for_new_version();
    } else {
        s_ready = true;
        load_values();
    }

    ESP_LOGI(TAG, "配置就绪：持久化=%s epoch=%lld valid=%lld tz=%lld",
             s_ready ? "是" : "否(仅内存)",
             (long long)s_value[SVC_CFG_EPOCH],
             (long long)s_value[SVC_CFG_TIME_VALID],
             (long long)s_value[SVC_CFG_TZ_MIN]);
    return ESP_OK;
}

uint32_t svc_config_write_count(void)
{
    return s_writes;
}

uint32_t svc_config_noop_count(void)
{
    return s_noops;
}

bool svc_config_ready(void)
{
    return s_ready;
}

int64_t svc_config_get(svc_cfg_key_t key)
{
    if (!key_valid(key)) {
        return 0;
    }
    return s_value[key];
}

esp_err_t svc_config_set(svc_cfg_key_t key, int64_t value)
{
    if (!key_valid(key)) {
        return ESP_ERR_INVALID_ARG;
    }

    value = clamp_to(&DESC[key], value);
    if (value == s_value[key]) {
        ++s_noops;              // 没变化就不写 Flash
        return ESP_OK;
    }

    const int64_t previous = s_value[key];
    s_value[key] = value;
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;   // 降级模式：只改内存
    }

    ++s_writes;
    const esp_err_t err = write_value(key, value);
    if (err != ESP_OK) {
        s_value[key] = previous;        // 写失败就回滚内存，保持 RAM 与 Flash 一致
        ESP_LOGE(TAG, "写入 %s 失败：%s", DESC[key].name, esp_err_to_name(err));
    }
    return err;
}
