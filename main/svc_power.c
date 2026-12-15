// main/svc_power.c —— 屏幕状态机实现。
//
// 只在状态"变化"时动背光，避免每秒都写一次 LEDC。
//
// 暗屏与熄屏的时间关系（P2.5 定稿）：
//   dim_after = auto_off * 2 / 3，且 auto_off = 0（永不）时两者都不启用。
//   30 s → 20 s 暗屏（即"提前 10 秒"，与 P2.4 的常量一致）；
//   15 s → 10 s；60 s → 40 s；300 s → 200 s。
//   单一公式保证"暗屏永不晚于熄屏"，不需要在设置页里做额外校验。
//
// 亮度有三个值，别混：
//   s_bright  —— 配置里的亮度（持久值）；
//   s_applied —— 当前真正打到背光上的亮度（设置页预览期间 != s_bright）；
//   DIM       —— 暗屏时的固定低亮度。
#include "svc_power.h"

#include "bsp_display.h"
#include "svc_config.h"
#include "svc_time.h"

#include "esp_log.h"
#include "lvgl.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "power";

static svc_power_state_t s_state = SVC_POWER_ACTIVE;
static int s_bright;            // 配置亮度
static int s_applied;           // 当前实际亮度（预览时会偏离配置值）
static int s_auto_off;          // 自动熄屏秒数，0 = 永不
static int s_dim_after;         // 由 s_auto_off 推导，0 = 不暗屏
static int64_t s_last_active_ms;
static int s_wake_key;          // 熄屏唤醒用的那颗键：它的 CLICK/LONG 也要吞掉，-1 = 无
static uint32_t s_standby_count;
static void (*s_standby_cb)(void);

static void derive_thresholds(void)
{
    s_dim_after = (s_auto_off > 0) ? (s_auto_off * 2 / 3) : 0;
}

// 显示休眠/唤醒的时序（P3.1）：
//   入睡 —— 先关背光（用户看不到面板进睡眠的过程），再 SLPIN；
//   唤醒 —— SLPOUT（驱动内含 100ms）→ 整屏标脏 → 等渲染一帧 → 才开背光。
//   "先重绘再开背光"避免旧画面/黑帧被看到。50ms 足够 LVGL 任务出一帧
//   （整屏 SPI 约 6ms @80MHz），且不重入 LVGL 渲染（不调 lv_refr_now）。
#define STANDBY_REPAINT_WAIT_MS 50

static void set_state(svc_power_state_t next)
{
    if (next == s_state) {
        return;
    }

    const svc_power_state_t previous = s_state;
    s_state = next;

    if (next == SVC_POWER_OFF) {
        // STANDBY：顺序是 背光 0 → 锁屏（回调）→ 面板 Sleep In。
        // 锁屏必须在 SLPIN 之前：SLPIN 自带 100ms 等待，先睡面板会留下
        // "已熄屏但未锁屏"的窗口，期间按键会直接落到页面上。
        bsp_display_backlight(0);
        if (s_standby_cb) {
            // 超时给足 1s：锁屏绝不能因为偶发的锁竞争被跳过（否则待机后不锁屏）。
            if (bsp_lvgl_lock(1000)) {
                s_standby_cb();
                bsp_lvgl_unlock();
            } else {
                ESP_LOGW(TAG, "待机回调未能取得 LVGL 锁");
            }
        }
        const esp_err_t e = bsp_display_sleep(true);
        if (e != ESP_OK) {
            ESP_LOGW(TAG, "面板睡眠失败：%s（仅背光关闭）", esp_err_to_name(e));
        }
        ++s_standby_count;
        ESP_LOGI(TAG, "屏幕 %d -> %d（STANDBY，面板已睡）", (int)previous, (int)next);
        return;
    }

    if (previous == SVC_POWER_OFF) {
        // 唤醒：面板 → 重绘 → 背光，顺序不能反。
        esp_err_t e = bsp_display_sleep(false);
        if (e != ESP_OK) {
            ESP_LOGW(TAG, "面板唤醒失败：%s（仍尝试恢复画面）", esp_err_to_name(e));
        }
        lv_obj_invalidate(lv_screen_active());
        vTaskDelay(pdMS_TO_TICKS(STANDBY_REPAINT_WAIT_MS));
    }

    int level = 0;
    switch (next) {
    case SVC_POWER_ACTIVE: level = s_applied; break;
    case SVC_POWER_DIM:    level = SVC_POWER_DIM_PERCENT; break;
    case SVC_POWER_OFF:    level = 0; break;
    }
    bsp_display_backlight((uint8_t)level);

    ESP_LOGI(TAG, "屏幕 %d -> %d（背光 %d）", (int)previous, (int)next, level);
}

void svc_power_init(void)
{
    s_bright = (int)svc_config_get(SVC_CFG_BRIGHT);
    s_applied = s_bright;
    s_auto_off = (int)svc_config_get(SVC_CFG_AUTO_OFF_S);
    derive_thresholds();

    s_state = SVC_POWER_ACTIVE;
    s_wake_key = -1;
    s_last_active_ms = svc_time_monotonic_ms();
    bsp_display_backlight((uint8_t)s_applied);

    if (s_auto_off > 0) {
        ESP_LOGI(TAG, "就绪：亮度 %d%%，暗屏 %ds，熄屏 %ds", s_bright, s_dim_after, s_auto_off);
    } else {
        ESP_LOGI(TAG, "就绪：亮度 %d%%，自动熄屏=永不（不暗屏、不熄屏、不自动锁屏）", s_bright);
    }
}

static void mark_active(void)
{
    s_last_active_ms = svc_time_monotonic_ms();
}

uint32_t svc_power_tick(void)
{
    if (s_state == SVC_POWER_OFF || s_auto_off == 0) {
        return 0;   // 熄屏后等输入唤醒；"永不"时任何自动迁移都不发生
    }

    const int64_t idle_ms = svc_time_monotonic_ms() - s_last_active_ms;
    uint32_t events = 0;

    if (idle_ms >= (int64_t)s_auto_off * 1000) {
        set_state(SVC_POWER_OFF);
        events |= SVC_POWER_EV_OFF;
    } else if (s_dim_after > 0 && idle_ms >= (int64_t)s_dim_after * 1000 &&
               s_state == SVC_POWER_ACTIVE) {
        set_state(SVC_POWER_DIM);
        events |= SVC_POWER_EV_DIM;
    }

    return events;
}

bool svc_power_ui_frozen(void)
{
    return s_state == SVC_POWER_OFF;
}

void svc_power_force_standby(void)
{
    if (s_auto_off == 0) {
        return;         // "永不"是用户选择，测试也不越过
    }
    // 把空闲时长推到阈值之外，走与真实到时完全相同的 tick 路径。
    s_last_active_ms = svc_time_monotonic_ms() - (int64_t)(s_auto_off + 1) * 1000;
    (void)svc_power_tick();
}

uint32_t svc_power_standby_count(void)
{
    return s_standby_count;
}

void svc_power_set_standby_cb(void (*cb)(void))
{
    s_standby_cb = cb;
}

#ifdef PASSPORT_SLEEP_PROBE
// LVGL lock held. The BSP suppresses the physical wake press until release.
void svc_power_probe_wake(void)
{
    if (s_state != SVC_POWER_OFF) return;
    s_wake_key = -1;
    set_state(SVC_POWER_ACTIVE);
    mark_active();
}
#endif

bool svc_power_filter_input(app_key_t key, app_ev_t ev)
{
    if (s_state != SVC_POWER_ACTIVE) {
        const bool was_off = (s_state == SVC_POWER_OFF);
        set_state(SVC_POWER_ACTIVE);
        mark_active();

        if (!was_off) {
            return false;       // 暗屏：亮屏 + 照常执行
        }

        // 熄屏：这一整轮按压只用于亮屏。记下这颗键，松手时的 CLICK/LONG 也一并吞掉，
        // 否则"按下亮屏、松手就解锁"会变成一次按键完成两件事。
        if (ev == APP_EV_PRESS) {
            s_wake_key = (int)key;
        }
        return true;
    }

    // 唤醒那一轮按压的收尾事件
    if (s_wake_key == (int)key) {
        if (ev == APP_EV_CLICK || ev == APP_EV_LONG) {
            s_wake_key = -1;
        }
        return true;
    }

    mark_active();
    return false;
}

svc_power_state_t svc_power_state(void)
{
    return s_state;
}

int svc_power_brightness(void)
{
    return s_bright;
}

int svc_power_applied_brightness(void)
{
    return s_applied;
}

int svc_power_auto_off(void)
{
    return s_auto_off;
}

int svc_power_dim_after(void)
{
    return s_dim_after;
}

void svc_power_preview_brightness(int percent)
{
    if (percent < 10) {
        percent = 10;
    } else if (percent > 100) {
        percent = 100;
    }

    s_applied = percent;
    if (s_state == SVC_POWER_ACTIVE) {
        bsp_display_backlight((uint8_t)s_applied);
    }
    mark_active();      // 调亮度算用户活动，不该因此被熄屏
}

void svc_power_commit_brightness(int percent)
{
    svc_power_preview_brightness(percent);
    s_bright = s_applied;           // 与夹紧后的值保持一致
    (void)svc_config_set(SVC_CFG_BRIGHT, s_bright);
    ESP_LOGI(TAG, "亮度已保存：%d%%", s_bright);
}

void svc_power_restore_brightness(void)
{
    s_applied = s_bright;
    if (s_state == SVC_POWER_ACTIVE) {
        bsp_display_backlight((uint8_t)s_applied);
    }
}

void svc_power_preview_auto_off(int seconds)
{
    if (seconds < 0) {
        seconds = 0;
    } else if (seconds > 3600) {
        seconds = 3600;
    }

    s_auto_off = seconds;
    derive_thresholds();
    mark_active();                  // 从"现在"重新计时，避免刚调完就立刻熄屏
}

void svc_power_commit_auto_off(int seconds)
{
    svc_power_preview_auto_off(seconds);
    (void)svc_config_set(SVC_CFG_AUTO_OFF_S, s_auto_off);

    if (s_auto_off > 0) {
        ESP_LOGI(TAG, "自动熄屏已保存：%ds（暗屏 %ds）", s_auto_off, s_dim_after);
    } else {
        ESP_LOGI(TAG, "自动熄屏已保存：永不");
    }
}

void svc_power_restore_auto_off(void)
{
    s_auto_off = (int)svc_config_get(SVC_CFG_AUTO_OFF_S);
    derive_thresholds();
}
