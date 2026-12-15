// main/page_set_clock.c —— 手动校时：年/月/日/时/分 五个字段 + 一行"保存"。
//
// 两级交互（P2.5 修订）：
//   浏览态 —— 上下选择要改的字段；OK 进入该字段的编辑；选中"保存"按 OK 才真正校时。
//   编辑态 —— 上下加减当前字段；OK 回到浏览态；OK 长按放弃本字段的本次修改。
// 这样"一进页面按键就改数"不会发生：先选，再改，最后显式保存。
//
// 右值聚焦框（ui_list_set_value_focus）用来区分"选中了这一行"和"正在调这个数"。
//
// 合法性由 svc_time 统一判定（svc_time_fields_valid / days_in_month），
// 本页只摆字段，不重复实现闰年或时区换算。
#include "page_set_clock.h"

#include "nav.h"
#include "svc_time.h"
#include "ui_kit.h"
#include "ui_theme.h"

#include "esp_log.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "set_clock";

#define HINT_BROWSE_L "上下选择"
#define HINT_BROWSE_FIELD "确定调整"
#define HINT_BROWSE_SAVE "确定保存"
#define HINT_EDIT_L "上下调整"
#define HINT_EDIT_R "确定完成"
#define HINT_WARN "--"

typedef enum {
    ROW_YEAR = 0,
    ROW_MONTH,
    ROW_DAY,
    ROW_HOUR,
    ROW_MIN,
    ROW_SAVE,
    ROW_COUNT
} clock_row_t;

static const char *const ROW_NAME[ROW_COUNT] = { "年", "月", "日", "时", "分", "保存" };

static ui_frame_t s_frame;
static ui_list_t s_list;
static ui_list_item_t s_items[ROW_COUNT];
static char s_value[ROW_COUNT][8];
static int s_field[ROW_COUNT];       // 保存行的值不使用
static bool s_created;
static bool s_editing;               // 是否处于某字段的编辑态
static int s_edit_origin;            // 进入编辑态时的字段值（长按放弃时恢复）
static bool s_hint_warn;             // 保存被拒时短暂显示 "--"

// 未校时从"2026-01-01 00:00"起步：明显是待调整的起点，不会被误认为真实时间。
#define DEFAULT_YEAR  2026
#define DEFAULT_MONTH 1
#define DEFAULT_DAY   1

// ---------------------------------------------------------------------------
// 显示
// ---------------------------------------------------------------------------
static void clamp_day(void)
{
    const int days = svc_time_days_in_month(s_field[ROW_YEAR], s_field[ROW_MONTH]);
    if (days > 0 && s_field[ROW_DAY] > days) {
        s_field[ROW_DAY] = days;
    }
    if (s_field[ROW_DAY] < 1) {
        s_field[ROW_DAY] = 1;
    }
}

static void format_field(int row)
{
    if (row == ROW_YEAR) {
        snprintf(s_value[row], sizeof(s_value[row]), "%04d", s_field[row]);
    } else {
        snprintf(s_value[row], sizeof(s_value[row]), "%02d", s_field[row]);
    }
}

static void refresh_values(void)
{
    for (int i = 0; i < ROW_MIN + 1; ++i) {
        format_field(i);
        ui_list_set_value(&s_list, (uint16_t)i, s_value[i]);
    }
}

static void refresh_hint(void)
{
    if (s_editing) {
        ui_frame_set_hint(&s_frame, HINT_EDIT_L, HINT_EDIT_R);
        return;
    }
    const int selected = ui_list_selected(&s_list);
    ui_frame_set_hint(&s_frame, HINT_BROWSE_L,
                      (selected == ROW_SAVE) ? HINT_BROWSE_SAVE : HINT_BROWSE_FIELD);
}

// ---------------------------------------------------------------------------
// 字段调整（只在编辑态调用）
// ---------------------------------------------------------------------------
static void adjust(int delta)
{
    const int row = ui_list_selected(&s_list);
    if (row < 0 || row > ROW_MIN) {
        return;
    }

    int value = s_field[row] + delta;

    switch ((clock_row_t)row) {
    case ROW_YEAR:
        if (value < SVC_TIME_YEAR_MIN) { value = SVC_TIME_YEAR_MIN; }
        if (value > SVC_TIME_YEAR_MAX) { value = SVC_TIME_YEAR_MAX; }
        break;
    case ROW_MONTH:
        if (value < 1) { value = 1; }
        if (value > 12) { value = 12; }
        break;
    case ROW_DAY: {
        const int days = svc_time_days_in_month(s_field[ROW_YEAR], s_field[ROW_MONTH]);
        if (value < 1) { value = 1; }
        if (days > 0 && value > days) { value = days; }
        break;
    }
    case ROW_HOUR:
        if (value < 0) { value = 0; }
        if (value > 23) { value = 23; }
        break;
    case ROW_MIN:
        if (value < 0) { value = 0; }
        if (value > 59) { value = 59; }
        break;
    default:
        return;
    }

    s_field[row] = value;
    if (row == ROW_YEAR || row == ROW_MONTH) {
        clamp_day();
    }
    refresh_values();
}

static void begin_edit(void)
{
    const int row = ui_list_selected(&s_list);
    if (row < 0 || row > ROW_MIN) {
        return;
    }
    s_editing = true;
    s_edit_origin = s_field[row];
    ui_list_set_value_focus(&s_list, (uint16_t)row, true);
    refresh_hint();
    ESP_LOGI(TAG, "开始调整 %s = %d", ROW_NAME[row], s_edit_origin);
}

static void finish_edit(bool keep)
{
    const int row = ui_list_selected(&s_list);
    if (!keep && row >= 0 && row <= ROW_MIN) {
        s_field[row] = s_edit_origin;
        refresh_values();
        ESP_LOGI(TAG, "放弃 %s 的本次调整，恢复 %d", ROW_NAME[row], s_edit_origin);
    }
    s_editing = false;
    ui_list_set_value_focus(&s_list, 0, false);
    refresh_hint();
}

static bool commit(void)
{
    const bool ok = svc_time_set_fields(s_field[ROW_YEAR], s_field[ROW_MONTH],
                                        s_field[ROW_DAY], s_field[ROW_HOUR],
                                        s_field[ROW_MIN]);
    if (!ok) {
        ESP_LOGW(TAG, "校时被拒绝：%04d-%02d-%02d %02d:%02d",
                 s_field[ROW_YEAR], s_field[ROW_MONTH], s_field[ROW_DAY],
                 s_field[ROW_HOUR], s_field[ROW_MIN]);
        return false;
    }
    ESP_LOGI(TAG, "校时成功：%04d-%02d-%02d %02d:%02d",
             s_field[ROW_YEAR], s_field[ROW_MONTH], s_field[ROW_DAY],
             s_field[ROW_HOUR], s_field[ROW_MIN]);
    return true;
}

// ---------------------------------------------------------------------------
// 页面钩子
// ---------------------------------------------------------------------------
static void load_initial(void)
{
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    if (svc_time_get_fields(&y, &mo, &d, &h, &mi)) {
        s_field[ROW_YEAR] = y;
        s_field[ROW_MONTH] = mo;
        s_field[ROW_DAY] = d;
        s_field[ROW_HOUR] = h;
        s_field[ROW_MIN] = mi;
        ESP_LOGI(TAG, "以当前时间为起点：%04d-%02d-%02d %02d:%02d", y, mo, d, h, mi);
    } else {
        s_field[ROW_YEAR] = DEFAULT_YEAR;
        s_field[ROW_MONTH] = DEFAULT_MONTH;
        s_field[ROW_DAY] = DEFAULT_DAY;
        s_field[ROW_HOUR] = 0;
        s_field[ROW_MIN] = 0;
        ESP_LOGW(TAG, "尚未校时，从默认起点 %04d-%02d-%02d 00:00 开始编辑",
                 DEFAULT_YEAR, DEFAULT_MONTH, DEFAULT_DAY);
    }
}

static void on_create(void)
{
    if (s_created) {
        return;
    }

    load_initial();
    s_editing = false;
    s_hint_warn = false;
    s_field[ROW_SAVE] = 0;

    for (int i = 0; i < ROW_COUNT; ++i) {
        s_items[i].label = ROW_NAME[i];
        if (i <= ROW_MIN) {
            format_field(i);
            s_items[i].value = s_value[i];
        } else {
            s_items[i].value = NULL;    // "保存"行没有右值
        }
    }
    s_items[ROW_SAVE].label = ROW_NAME[ROW_SAVE];   // 无右值时行名独占整行

    ui_frame_create(&s_frame, "日期时间");
    ui_list_create(&s_list, s_frame.content, s_items, ROW_COUNT);
    ui_list_set_selected(&s_list, 0);
    ui_frame_load(&s_frame);

    s_created = true;
    refresh_hint();
    ESP_LOGI(TAG, "进入校时页：浏览态");
}

static void on_destroy(void)
{
    if (!s_created) {
        return;
    }
    ui_frame_destroy(&s_frame);     // 临时字段随页面一起丢弃，系统时间未改
    memset(&s_list, 0, sizeof(s_list));
    s_created = false;
    s_editing = false;
}

static void on_key(app_key_t key, app_ev_t ev)
{
    if (ev == APP_EV_PRESS) {
        if (key == APP_KEY_UP) {
            if (s_editing) {
                adjust(+1);
            } else {
                ui_list_move(&s_list, -1);
                refresh_hint();
            }
        } else if (key == APP_KEY_DOWN) {
            if (s_editing) {
                adjust(-1);
            } else {
                ui_list_move(&s_list, +1);
                refresh_hint();
            }
        }
        return;
    }

    if (ev != APP_EV_CLICK || key != APP_KEY_OK) {
        return;
    }

    if (s_editing) {
        finish_edit(true);          // OK 完成当前字段，回到浏览态
        return;
    }

    if (ui_list_selected(&s_list) == ROW_SAVE) {
        if (commit()) {
            nav_pop();
        } else {
            s_hint_warn = true;
            ui_frame_set_hint(&s_frame, NULL, HINT_WARN);
        }
        return;
    }

    begin_edit();
}

// OK 长按：编辑态 = 放弃本字段修改；浏览态 = 取消整次校时并返回。
static void on_back(void)
{
    if (s_editing) {
        finish_edit(false);
        return;
    }
    nav_pop();
}

static void on_tick(void)
{
    if (s_hint_warn) {
        s_hint_warn = false;
        refresh_hint();
    }
}

const ui_page_t page_set_clock_page = {
    .id = "set_clock",
    .on_create = on_create,
    .on_destroy = on_destroy,
    .on_key = on_key,
    .on_tick = on_tick,
    .on_back = on_back,
};
