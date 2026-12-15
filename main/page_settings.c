// main/page_settings.c —— 系统设置：五项，其中三项在第一级就地编辑。
//
// 为什么不做二级页：
//   亮度、自动熄屏、时区都只有一个数值。为它们各开一页，用户要按三次键才能改一档，
//   而且"进入页面 → 调整 → 确认 → 返回"四步里有两步只是导航。改成就地编辑后：
//     OK 进入编辑 → UP/DOWN 调整 → OK 完成；OK 长按取消。
//   日期时间与关于内容多，仍然进入下一级。
//
// 编辑期间的落盘规则（与 P2.5 定稿一致）：
//   调整只改运行时值（亮度直接改背光、时区直接改显示、熄屏时长直接生效），
//   **确认才写 NVS**；取消或页面被销毁（例如熄屏自动锁屏）时恢复原值。
#include "page_settings.h"

#include "nav.h"
#include "page_about.h"
#include "page_set_clock.h"
#include "svc_power.h"
#include "svc_time.h"
#include "ui_kit.h"
#include "ui_theme.h"

#include "esp_log.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "settings";

#define HINT_LEFT   "上下选择"
#define HINT_RIGHT  "确定进入"
#define HINT_EDIT_L "上下调整"
#define HINT_EDIT_R "确定完成"

typedef enum {
    ITEM_BRIGHT = 0,
    ITEM_AUTO_OFF,
    ITEM_CLOCK,
    ITEM_TZ,
    ITEM_ABOUT,
    ITEM_COUNT
} settings_item_t;

// 正在就地编辑哪一项。ITEM_CLOCK / ITEM_ABOUT 永远不进编辑态（它们是子页面）。
typedef enum {
    EDIT_NONE = 0,
    EDIT_BRIGHT,
    EDIT_AUTO_OFF,
    EDIT_TZ
} edit_kind_t;

static const char *const ROW_NAME[ITEM_COUNT] = {
    "亮度", "自动熄屏", "日期时间", "时区", "关于",
};

// 自动熄屏的候选值，0 = 永不。上下键在这里面循环。
static const int OFF_OPTIONS[] = { 15, 30, 60, 120, 300, 0 };
#define OFF_COUNT ((int)(sizeof(OFF_OPTIONS) / sizeof(OFF_OPTIONS[0])))

static ui_frame_t s_frame;
static ui_list_t s_list;
static ui_list_item_t s_items[ITEM_COUNT];
static char s_value[ITEM_COUNT][16];
static bool s_created;
static uint16_t s_saved_selected;

static edit_kind_t s_edit;
static int s_edit_value;        // 编辑中的临时值
static int s_edit_origin;       // 进入编辑前的值，取消时恢复

// ---------------------------------------------------------------------------
// 显示
// ---------------------------------------------------------------------------
static void format_auto_off(char *buf, size_t size, int seconds)
{
    if (seconds <= 0) {
        snprintf(buf, size, "永不");
    } else if (seconds < 60) {
        snprintf(buf, size, "%d 秒", seconds);
    } else {
        snprintf(buf, size, "%d 分", seconds / 60);
    }
}

static void refresh_values(void)
{
    // 显示"当前生效值"而不是"已保存值"：就地调节时数字要跟着背光实时变。
    snprintf(s_value[ITEM_BRIGHT], sizeof(s_value[ITEM_BRIGHT]), "%d%%",
             svc_power_applied_brightness());
    format_auto_off(s_value[ITEM_AUTO_OFF], sizeof(s_value[ITEM_AUTO_OFF]),
                    svc_power_auto_off());
    svc_time_format_tz(s_value[ITEM_TZ], sizeof(s_value[ITEM_TZ]), svc_time_tz_min());

    for (int i = 0; i < ITEM_COUNT; ++i) {
        s_items[i].label = ROW_NAME[i];
    }
    s_items[ITEM_CLOCK].value = NULL;
    s_items[ITEM_ABOUT].value = NULL;
    s_items[ITEM_BRIGHT].value = s_value[ITEM_BRIGHT];
    s_items[ITEM_AUTO_OFF].value = s_value[ITEM_AUTO_OFF];
    s_items[ITEM_TZ].value = s_value[ITEM_TZ];

    for (int i = 0; i < ITEM_COUNT; ++i) {
        ui_list_set_value(&s_list, (uint16_t)i, s_items[i].value);
    }
}

// ---------------------------------------------------------------------------
// 就地编辑
// ---------------------------------------------------------------------------
static int off_index_of(int seconds)
{
    for (int i = 0; i < OFF_COUNT; ++i) {
        if (OFF_OPTIONS[i] == seconds) {
            return i;
        }
    }
    return 1;   // 不在候选里（例如被夹紧过）时按默认 30 秒定位
}

static int clamp_int(int value, int min, int max)
{
    if (value < min) {
        return min;
    }
    return (value > max) ? max : value;
}

static void begin_edit(edit_kind_t kind, int value)
{
    s_edit = kind;
    s_edit_value = value;
    s_edit_origin = value;
    ui_frame_set_hint(&s_frame, HINT_EDIT_L, HINT_EDIT_R);
    // 把焦点显式画在右值上：行反白只表示"选中这行"，框住数值才表示"上下键在调这个数"。
    ui_list_set_value_focus(&s_list, (uint16_t)ui_list_selected(&s_list), true);
    ESP_LOGI(TAG, "开始编辑 %s（当前 %d）", kind == EDIT_BRIGHT ? "亮度" :
             (kind == EDIT_AUTO_OFF ? "自动熄屏" : "时区"), value);
}

static void end_edit(void)
{
    s_edit = EDIT_NONE;
    ui_list_set_value_focus(&s_list, 0, false);     // 去掉聚焦框
    ui_frame_set_hint(&s_frame, HINT_LEFT, HINT_RIGHT);
}

static void apply_preview(void)
{
    switch (s_edit) {
    case EDIT_BRIGHT:   svc_power_preview_brightness(s_edit_value); break;
    case EDIT_AUTO_OFF: svc_power_preview_auto_off(s_edit_value); break;
    case EDIT_TZ:       svc_time_set_tz(s_edit_value, false); break;
    default: break;
    }
}

static void adjust(int direction)
{
    switch (s_edit) {
    case EDIT_BRIGHT:
        s_edit_value = clamp_int(s_edit_value + direction * 10, 10, 100);
        break;
    case EDIT_AUTO_OFF: {
        int index = off_index_of(s_edit_value);
        index = (index + direction + OFF_COUNT) % OFF_COUNT;
        s_edit_value = OFF_OPTIONS[index];
        break;
    }
    case EDIT_TZ:
        // 步长 15 分钟：覆盖 +5:45（尼泊尔）、+8:45（澳西）这类四分之一时区。
        s_edit_value = clamp_int(s_edit_value + direction * 15, -720, 840);
        break;
    default:
        return;
    }

    apply_preview();
    refresh_values();       // 右值即时更新，用户能直接看到当前档位
}

static void commit_edit(void)
{
    switch (s_edit) {
    case EDIT_BRIGHT:   svc_power_commit_brightness(s_edit_value); break;
    case EDIT_AUTO_OFF: svc_power_commit_auto_off(s_edit_value); break;
    case EDIT_TZ:       svc_time_set_tz(s_edit_value, true); break;
    default: break;
    }
    ESP_LOGI(TAG, "确认编辑值 %d", s_edit_value);
    end_edit();
}

static void cancel_edit(void)
{
    switch (s_edit) {
    case EDIT_BRIGHT:   svc_power_restore_brightness(); break;
    case EDIT_AUTO_OFF: svc_power_restore_auto_off(); break;
    case EDIT_TZ:       svc_time_set_tz(s_edit_origin, false); break;
    default: break;
    }
    if (s_edit != EDIT_NONE) {
        ESP_LOGI(TAG, "取消编辑，恢复 %d", s_edit_origin);
    }
    end_edit();
    refresh_values();
}

// ---------------------------------------------------------------------------
// 页面钩子
// ---------------------------------------------------------------------------
static void on_create(void)
{
    if (s_created) {
        return;
    }

    s_edit = EDIT_NONE;
    for (int i = 0; i < ITEM_COUNT; ++i) {
        s_items[i].label = ROW_NAME[i];
        s_items[i].value = NULL;
    }

    ui_frame_create(&s_frame, "设置");
    ui_frame_set_hint(&s_frame, HINT_LEFT, HINT_RIGHT);
    ui_list_create(&s_list, s_frame.content, s_items, ITEM_COUNT);
    ui_list_set_selected(&s_list, (int)s_saved_selected);
    ui_frame_load(&s_frame);

    s_created = true;
    refresh_values();
    ui_list_refresh(&s_list);       // 有无右值会影响行名宽度，需整表重排一次
    ESP_LOGI(TAG, "进入设置，恢复选中=%d", (int)s_saved_selected);
}

static void on_destroy(void)
{
    if (!s_created) {
        return;
    }
    // 编辑中被销毁（熄屏自动锁屏）也要恢复原值，不留半截状态。
    if (s_edit != EDIT_NONE) {
        cancel_edit();
    }
    s_saved_selected = (uint16_t)ui_list_selected(&s_list);
    ui_frame_destroy(&s_frame);
    memset(&s_list, 0, sizeof(s_list));
    s_created = false;
}

static void on_key(app_key_t key, app_ev_t ev)
{
    if (ev == APP_EV_PRESS) {
        // 注意两个方向不要写反：列表里 UP = 选中项上移（-1），
        // 编辑态里 UP = 数值增大（+1）。写反会让"上"变成"调小"。
        if (key == APP_KEY_UP) {
            if (s_edit != EDIT_NONE) {
                adjust(+1);
            } else {
                ui_list_move(&s_list, -1);
            }
        } else if (key == APP_KEY_DOWN) {
            if (s_edit != EDIT_NONE) {
                adjust(-1);
            } else {
                ui_list_move(&s_list, +1);
            }
        }
        return;
    }

    if (ev != APP_EV_CLICK || key != APP_KEY_OK) {
        return;
    }

    if (s_edit != EDIT_NONE) {
        commit_edit();
        return;
    }

    switch ((settings_item_t)ui_list_selected(&s_list)) {
    case ITEM_BRIGHT:   begin_edit(EDIT_BRIGHT, svc_power_brightness()); break;
    case ITEM_AUTO_OFF: begin_edit(EDIT_AUTO_OFF, svc_power_auto_off()); break;
    case ITEM_TZ:       begin_edit(EDIT_TZ, svc_time_tz_min()); break;
    case ITEM_CLOCK:    (void)nav_push(&page_set_clock_page); break;
    case ITEM_ABOUT:    (void)nav_push(&page_about_page); break;
    default: break;
    }
}

// OK 长按：编辑中是"取消并留在本页"，否则是"返回上一级"。
static void on_back(void)
{
    if (s_edit != EDIT_NONE) {
        cancel_edit();
        return;
    }
    nav_pop();
}

static void on_tick(void)
{
    if (s_created) {
        refresh_values();
    }
}

const ui_page_t page_settings_page = {
    .id = "settings",
    .on_create = on_create,
    .on_destroy = on_destroy,
    .on_key = on_key,
    .on_tick = on_tick,
    .on_back = on_back,
};
