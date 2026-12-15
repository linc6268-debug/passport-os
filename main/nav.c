// main/nav.c —— 导航实现：栈切换 + 1Hz 心跳 + 按键路由。
//
// 关键约束（见 nav.h）：
//   - 除 nav_handle_key 外，所有函数假定调用方已持 LVGL 锁；
//   - 切换严格"先销毁旧页，再创建新页"，不保留任何页面对象。
#include "nav.h"

#include "bsp_display.h"
#include "nav_core.h"
#include "svc_power.h"
#include "ui_kit.h"

#include "esp_log.h"
#include "lvgl.h"

#include <stddef.h>

static const char *TAG = "nav";

// 取锁超时：与 UI 其他路径一致。超时说明 LVGL 正在长帧，丢弃这次按键比卡死好。
#define NAV_LOCK_TIMEOUT_MS 200

#define NAV_TICK_MS 1000

static nav_stack_t s_stack;
static const ui_page_t *s_root;
static const ui_page_t *s_lock_page;
static const ui_page_t *s_current;
static lv_timer_t *s_tick_timer;
static bool s_locked;
static uint32_t s_ui_ticks;

// 销毁当前页 → 记录新页 → 创建新页。current 为 NULL 时只销毁。
static void switch_to(const ui_page_t *page)
{
    if (s_current && s_current->on_destroy) {
        s_current->on_destroy();
    }
    s_current = page;
    if (page && page->on_create) {
        page->on_create();
    }
    ESP_LOGD(TAG, "page=%s depth=%u", page && page->id ? page->id : "-",
             (unsigned)nav_core_depth(&s_stack));
}

// 1Hz 心跳。运行在 LVGL 任务内，且 lv_timer_handler 已持有 LVGL 锁。
// 顺序：电源状态机 → （可能锁屏）→ 页面刷新 → 状态栏统一刷新。
// 页面刷新在前、状态栏在后，保证同一帧里状态栏不会被页面的标题覆盖。
static void tick_cb(lv_timer_t *timer)
{
    (void)timer;

    // 电源状态机永远跑：进入待机由它触发，与 UI 无关。
    // 锁屏不再在这里做——svc_power 在面板睡眠之前会回调 nav_lock（见 standby_cb），
    // 保证"先锁屏、再熄面板"，也覆盖 force_standby 等非心跳路径。
    (void)svc_power_tick();

    // STANDBY：停掉纯视觉更新（时钟/状态栏）。屏幕不刷新就没有脏区，
    // 配合面板 Sleep In，SPI 不再有像素传输。系统时间/电量仍由 app_maint 维护。
    // 唤醒走输入路径（nav_handle_key → svc_power_filter_input），不依赖本回调。
    if (svc_power_ui_frozen()) {
        return;
    }

    ++s_ui_ticks;
    if (s_current && s_current->on_tick) {
        s_current->on_tick();
    }
    ui_kit_refresh_status();
}

void nav_start(const ui_page_t *root)
{
    if (!root || s_current) {
        return;
    }
    s_root = root;
    nav_core_reset(&s_stack, root);
    s_current = NULL;
    switch_to(root);

    if (!s_tick_timer) {
        s_tick_timer = lv_timer_create(tick_cb, NAV_TICK_MS, NULL);
        if (!s_tick_timer) {
            ESP_LOGE(TAG, "心跳定时器创建失败，页面将不再自动刷新");
        }
    }
}

bool nav_push(const ui_page_t *page)
{
    if (!page || !s_current) {
        return false;
    }
    if (!nav_core_push(&s_stack, page)) {
        ESP_LOGW(TAG, "栈已满（%d 层），拒绝进入 %s", NAV_MAX_DEPTH,
                 page->id ? page->id : "?");
        return false;
    }
    switch_to(page);
    return true;
}

bool nav_pop(void)
{
    const ui_page_t *next = nav_core_pop(&s_stack);
    if (!next) {
        return false;
    }
    switch_to(next);
    return true;
}

void nav_replace(const ui_page_t *page)
{
    if (!page || !s_current) {
        return;
    }
    if (!nav_core_replace(&s_stack, page)) {
        return;
    }
    switch_to(page);
}

void nav_set_lock_page(const ui_page_t *lock_page)
{
    s_lock_page = lock_page;
}

void nav_lock(void)
{
    if (s_locked || !s_lock_page || !s_current) {
        return;
    }
    s_locked = true;
    switch_to(s_lock_page);     // 锁屏不进栈
    ESP_LOGI(TAG, "已锁屏（栈深仍为 %u）", (unsigned)nav_core_depth(&s_stack));
}

void nav_unlock(void)
{
    if (!s_locked) {
        return;
    }
    s_locked = false;
    if (!s_root) {
        return;
    }
    // 解锁统一回根页（菜单），栈深归 1。
    nav_core_reset(&s_stack, s_root);
    switch_to(s_root);
    ESP_LOGI(TAG, "已解锁，回到 %s（深度 %u）", s_root->id ? s_root->id : "?",
             (unsigned)nav_core_depth(&s_stack));
}

bool nav_is_locked(void)
{
    return s_locked;
}

void nav_handle_key(app_key_t key, app_ev_t ev)
{
    if (!bsp_lvgl_lock(NAV_LOCK_TIMEOUT_MS)) {
        ESP_LOGW(TAG, "LVGL 忙，丢弃 key=%d ev=%d", (int)key, (int)ev);
        return;
    }

    // 1) 先过电源过滤：熄灭状态下的第一次按下只唤醒，整轮按压都被吞掉。
    if (svc_power_filter_input(key, ev)) {
        bsp_lvgl_unlock();
        return;
    }

    // 2) 锁屏是系统级状态：**任意键短按即解锁**（长按不参与）。
    //    熄屏时的第一下按键已被 svc_power 吞掉，所以到这里的一定是"第二下"。
    if (s_locked) {
        if (ev == APP_EV_CLICK) {
            nav_unlock();
        }
        bsp_lvgl_unlock();
        return;
    }

    // 3) 全局语义：UP 长按 = 立即锁屏（任意页生效，锁屏本身除外）。
    if (key == APP_KEY_UP && ev == APP_EV_LONG) {
        nav_lock();
        bsp_lvgl_unlock();
        return;
    }

    // 4) 全局语义：OK 长按 = 返回上一层。根页不响应。
    //    页面定义了 on_back 时由页面处理（取消编辑后自己 nav_pop），nav 不重复出栈。
    if (key == APP_KEY_OK && ev == APP_EV_LONG) {
        if (s_current && s_current->on_back) {
            s_current->on_back();
        } else if (!nav_pop()) {
            ESP_LOGD(TAG, "根页收到 OK 长按，无动作");
        }
    } else if (s_current && s_current->on_key) {
        s_current->on_key(key, ev);
    }

    bsp_lvgl_unlock();
}

const ui_page_t *nav_current(void)
{
    return s_current;
}

uint8_t nav_depth(void)
{
    return nav_core_depth(&s_stack);
}

uint32_t nav_ui_ticks(void)
{
    return s_ui_ticks;
}
