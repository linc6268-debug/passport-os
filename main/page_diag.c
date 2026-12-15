// main/page_diag.c —— 硬件诊断页：ui_frame + ui_list 的组合示例。
//
// 结构：状态栏 "诊断" + 时间 + 电量 | 5 行列表 | 提示栏
//
// 状态栏由 ui_kit 统一刷新，本页只写内容区。
// 数据来源：电量/堆/丢弃数在 1Hz 心跳里读缓存；按键与次数在 on_key 里更新。
//
// P2.5 起手动校时由 设置 → 日期时间 提供，本页不再保留临时校时入口。
#include "page_diag.h"

#include "app_input.h"
#include "app_monitor.h"
#include "app_power.h"
#include "ui_kit.h"
#include "ui_theme.h"

#include "esp_log.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "diag";

#define VALUE_MAX 24

typedef enum {
    ROW_BATTERY = 0,
    ROW_HEAP,
    ROW_LAST_KEY,
    ROW_OK_COUNT,
    ROW_DROPPED,
    ROW_COUNT
} diag_row_t;

static const char *const ROW_NAME[ROW_COUNT] = {
    "电量", "内存", "按键", "次数", "丢弃",
};

static ui_frame_t s_frame;
static ui_list_t s_list;
// 行值缓冲区：地址稳定，列表只存指针，因此改值不需要重建行。
static char s_value[ROW_COUNT][VALUE_MAX];
static ui_list_item_t s_items[ROW_COUNT];
static bool s_created;
static uint32_t s_ok_count;

// ---------------------------------------------------------------------------
// 内部工具（假定已持锁）
// ---------------------------------------------------------------------------
static void set_row(diag_row_t row, const char *text)
{
    snprintf(s_value[row], VALUE_MAX, "%s", text);
    ui_list_set_value(&s_list, (uint16_t)row, s_value[row]);
}

static void refresh_rows(void)
{
    char text[32];

    const int soc = app_power_soc();
    const int mv = app_power_mv();

    if (soc < 0 || mv < 0) {
        set_row(ROW_BATTERY, UI_TXT_VALUE_UNSET);
    } else {
        // 只留电压：百分比已在状态栏显示，两个都写会撑爆右值列
        snprintf(text, sizeof(text), "%dmV", mv);
        set_row(ROW_BATTERY, text);
    }

    app_memory_t mem;
    app_monitor_sample(&mem);
    snprintf(text, sizeof(text), "%luK/%luK",
             (unsigned long)(mem.free_bytes / 1024U),
             (unsigned long)(mem.largest_bytes / 1024U));
    set_row(ROW_HEAP, text);

    snprintf(text, sizeof(text), "%lu", (unsigned long)app_input_dropped());
    set_row(ROW_DROPPED, text);
}

// 递归统计整页对象数（screen 自身计入）。只在进入页面时算一次，用于记录内存基线。
static int count_subtree(const lv_obj_t *obj)
{
    int total = 1;
    const uint32_t children = lv_obj_get_child_count(obj);
    for (uint32_t i = 0; i < children; ++i) {
        total += count_subtree(lv_obj_get_child(obj, (int32_t)i));
    }
    return total;
}

// ---------------------------------------------------------------------------
// 页面钩子
// ---------------------------------------------------------------------------
static void on_create(void)
{
    if (s_created) {
        return;
    }

    for (int i = 0; i < ROW_COUNT; ++i) {
        if (s_value[i][0] == '\0') {
            snprintf(s_value[i], VALUE_MAX, "%s", UI_TXT_VALUE_UNSET);
        }
        s_items[i].label = ROW_NAME[i];
        s_items[i].value = s_value[i];
    }

    ui_frame_create(&s_frame, "诊断");
    ui_frame_set_hint(&s_frame, "上下选择", "确定计数");
    ui_list_create(&s_list, s_frame.content, s_items, ROW_COUNT);
    ui_frame_load(&s_frame);

    s_created = true;
    refresh_rows();
    ESP_LOGI(TAG, "进入诊断页，对象数=%d", count_subtree(s_frame.screen));
}

static void on_destroy(void)
{
    if (!s_created) {
        return;
    }
    ui_frame_destroy(&s_frame);     // screen 释放后 list 内部指针全部失效
    memset(&s_list, 0, sizeof(s_list));
    s_created = false;
    ESP_LOGI(TAG, "离开诊断页");
}

static void on_key(app_key_t key, app_ev_t ev)
{
    char text[32];

    // 方向键认"按下"，OK 认"松开"（与 page_menu 同一规则）。
    if (ev == APP_EV_PRESS) {
        if (key == APP_KEY_UP) {
            ui_list_move(&s_list, -1);
        } else if (key == APP_KEY_DOWN) {
            ui_list_move(&s_list, +1);
        }
    } else if (ev == APP_EV_CLICK && key == APP_KEY_OK) {
        ++s_ok_count;
        snprintf(text, sizeof(text), "%lu", (unsigned long)s_ok_count);
        set_row(ROW_OK_COUNT, text);
    }

    snprintf(text, sizeof(text), "%s %s", app_input_key_name(key), app_input_ev_name(ev));
    set_row(ROW_LAST_KEY, text);
}

static void on_tick(void)
{
    if (s_created) {
        refresh_rows();
    }
}

const ui_page_t page_diag_page = {
    .id = "diag",
    .on_create = on_create,
    .on_destroy = on_destroy,
    .on_key = on_key,
    .on_tick = on_tick,
};
