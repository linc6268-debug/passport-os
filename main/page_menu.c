// main/page_menu.c —— 主菜单：纵向列表 + 进入子页。
//
// 本页是**根页**（P2.6 起取消桌面层）：开机直达，`OK 长按` 在这里没有上一层可退，
// 因此是无动作。锁屏解锁后也直接落在本页。
//
// 状态栏（时间/电量）由 ui_kit 统一刷新，本页不再自己查询；
// 离开时记住选中项，回来时恢复 —— 单页存活策略不变，只是把索引存在页面静态量里。
//
// 线程规则：钩子由 nav 在持锁上下文中调用，本文件不加锁。
#include "page_menu.h"

#include "nav.h"
#include "page_diag.h"
#include "page_settings.h"
#include "ui_kit.h"
#include "ui_theme.h"

#include "esp_log.h"

#include <string.h>

static const char *TAG = "menu";

#define HINT_LEFT "上下选择"
#define HINT_RIGHT "确定打开"
#define HINT_WARN "--"

typedef enum {
    ITEM_DIAGNOSTICS = 0,
    ITEM_SETTINGS,
    ITEM_COUNT
} menu_item_t;

static const ui_list_item_t ITEMS[ITEM_COUNT] = {
    { "诊断", NULL },
    { "设置", NULL },
};

static ui_frame_t s_frame;
static ui_list_t s_list;
static bool s_created;
static bool s_hint_warn;            // 提示栏右侧正在显示 "--"，下一次心跳恢复
static uint16_t s_saved_selected;   // 跨页面保留的选中索引

// 无效操作反馈：提示栏右侧改成 "--"，由 1Hz 心跳恢复。
// 用一个布尔量而不是定时器，避免为一次性提示再开一个 lv_timer。
static void warn_unavailable(void)
{
    s_hint_warn = true;
    ui_frame_set_hint(&s_frame, NULL, HINT_WARN);
}

static void on_create(void)
{
    if (s_created) {
        return;
    }

    ui_frame_create(&s_frame, "菜单");
    ui_frame_set_hint(&s_frame, HINT_LEFT, HINT_RIGHT);
    ui_list_create(&s_list, s_frame.content, ITEMS, ITEM_COUNT);
    ui_list_set_selected(&s_list, (int)s_saved_selected);
    ui_frame_load(&s_frame);

    s_created = true;
    s_hint_warn = false;
    ESP_LOGI(TAG, "进入菜单，恢复选中=%d", (int)s_saved_selected);
}

static void on_destroy(void)
{
    if (!s_created) {
        return;
    }
    // 必须在销毁对象前取索引：frame 释放后 list 里的指针全部失效。
    s_saved_selected = (uint16_t)ui_list_selected(&s_list);
    ui_frame_destroy(&s_frame);
    memset(&s_list, 0, sizeof(s_list));
    s_created = false;
}

static void on_key(app_key_t key, app_ev_t ev)
{
    // 方向键认"按下"（立即响应），确认键认"松开"（这样长按 OK 不会被误当成确认）。
    if (ev == APP_EV_PRESS) {
        if (key == APP_KEY_UP) {
            ui_list_move(&s_list, -1);
        } else if (key == APP_KEY_DOWN) {
            ui_list_move(&s_list, +1);
        }
        return;
    }

    if (ev != APP_EV_CLICK || key != APP_KEY_OK) {
        return;         // 长按由 nav 统一处理；方向键的 CLICK 已由 PRESS 消费
    }

    const ui_page_t *target = (ui_list_selected(&s_list) == ITEM_DIAGNOSTICS)
                                  ? &page_diag_page
                                  : &page_settings_page;
    if (!nav_push(target)) {
        warn_unavailable();             // 栈满
    }
}

static void on_tick(void)
{
    if (s_hint_warn) {
        s_hint_warn = false;
        ui_frame_set_hint(&s_frame, NULL, HINT_RIGHT);
    }
}

const ui_page_t page_menu_page = {
    .id = "menu",
    .on_create = on_create,
    .on_destroy = on_destroy,
    .on_key = on_key,
    .on_tick = on_tick,
};
