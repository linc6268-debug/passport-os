// main/ui_kit.c —— 页面骨架与纵向列表的实现。
//
// 所有函数假定调用方已持 LVGL 锁（见 ui_kit.h 的线程规则）。
#include "ui_kit.h"

#include "ui_list_math.h"

#include "app_power.h"
#include "svc_time.h"

#include <stdio.h>
#include <string.h>

// "当前页面"登记表：状态栏的数据源只此一处，页面不再各自查询时间/电量。
static ui_frame_t *s_status_frame;

// 最近创建的列表：仅供调试/测试读取选中索引；不影响任何绘制逻辑。
static ui_list_t *s_active_list;

// 去掉 lv_obj 的默认外观（滚动、边框、圆角、内边距），只保留可定位的容器。
static void strip_defaults(lv_obj_t *obj)
{
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(obj, 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
}

lv_obj_t *ui_kit_divider(lv_obj_t *parent, int y)
{
    lv_obj_t *line = lv_obj_create(parent);
    strip_defaults(line);
    lv_obj_set_pos(line, UI_MARGIN_X, y);
    lv_obj_set_size(line, UI_W - 2 * UI_MARGIN_X, UI_LINE_W);
    lv_obj_set_style_bg_color(line, lv_color_hex(UI_FG), 0);
    lv_obj_set_style_bg_opa(line, LV_OPA_COVER, 0);
    return line;
}

lv_obj_t *ui_kit_label(lv_obj_t *parent, const char *text,
                       const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text ? text : "");
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

// ---------------------------------------------------------------------------
// 页面骨架
// ---------------------------------------------------------------------------
void ui_frame_create(ui_frame_t *frame, const char *title)
{
    if (!frame) {
        return;
    }
    memset(frame, 0, sizeof(*frame));

    frame->screen = lv_obj_create(NULL);
    strip_defaults(frame->screen);
    lv_obj_set_style_bg_color(frame->screen, lv_color_hex(UI_BG), 0);
    lv_obj_set_style_bg_opa(frame->screen, LV_OPA_COVER, 0);

    // ---- 状态栏 ----
    lv_obj_t *status = lv_obj_create(frame->screen);
    strip_defaults(status);
    lv_obj_set_pos(status, 0, 0);
    lv_obj_set_size(status, UI_W, UI_STATUS_H);

    frame->status_left = ui_kit_label(status, title ? title : "", UI_FONT_STATUS, UI_FG);
    lv_obj_align(frame->status_left, LV_ALIGN_LEFT_MID, UI_MARGIN_X, 0);

    frame->status_time = true;
    frame->status_mid = ui_kit_label(status, "", UI_FONT_STATUS, UI_FG);
    lv_obj_set_width(frame->status_mid, UI_STATUS_MID_W);
    lv_obj_set_style_text_align(frame->status_mid, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(frame->status_mid, LV_ALIGN_CENTER, 0, 0);

    frame->status_right = ui_kit_label(status, "", UI_FONT_STATUS, UI_FG);
    lv_obj_set_width(frame->status_right, UI_STATUS_RIGHT_W);
    lv_obj_set_style_text_align(frame->status_right, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(frame->status_right, LV_ALIGN_RIGHT_MID, -UI_MARGIN_X, 0);

    (void)ui_kit_divider(frame->screen, UI_STATUS_H - UI_LINE_W);

    // ---- 内容区（页面/列表的父对象） ----
    frame->content = lv_obj_create(frame->screen);
    strip_defaults(frame->content);
    lv_obj_set_pos(frame->content, 0, UI_CONTENT_Y);
    lv_obj_set_size(frame->content, UI_W, UI_CONTENT_H);

    // ---- 提示栏 ----
    (void)ui_kit_divider(frame->screen, UI_H - UI_HINT_H - UI_LINE_W);

    lv_obj_t *hint = lv_obj_create(frame->screen);
    strip_defaults(hint);
    lv_obj_set_pos(hint, 0, UI_H - UI_HINT_H);
    lv_obj_set_size(hint, UI_W, UI_HINT_H);

    frame->hint_left = ui_kit_label(hint, "", UI_FONT_STATUS, UI_FG_DIM);
    lv_obj_align(frame->hint_left, LV_ALIGN_LEFT_MID, UI_MARGIN_X, 0);

    frame->hint_right = ui_kit_label(hint, "", UI_FONT_STATUS, UI_FG);
    lv_obj_set_width(frame->hint_right, UI_HINT_RIGHT_W);
    lv_obj_set_style_text_align(frame->hint_right, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(frame->hint_right, LV_ALIGN_RIGHT_MID, -UI_MARGIN_X, 0);
}

void ui_frame_destroy(ui_frame_t *frame)
{
    if (!frame) {
        return;
    }
    if (s_status_frame == frame) {
        s_status_frame = NULL;
    }
    if (frame->screen) {
        lv_obj_delete(frame->screen);   // 子对象由 LVGL 一并释放
    }
    memset(frame, 0, sizeof(*frame));
}

void ui_frame_set_status(ui_frame_t *frame, const char *left, const char *right)
{
    if (!frame) {
        return;
    }
    if (left && frame->status_left) {
        lv_label_set_text(frame->status_left, left);
    }
    if (right && frame->status_right) {
        lv_label_set_text(frame->status_right, right);
    }
}

void ui_frame_set_status_mid(ui_frame_t *frame, const char *text)
{
    if (!frame || !text || !frame->status_mid) {
        return;
    }
    lv_label_set_text(frame->status_mid, text);
}

void ui_frame_set_hint(ui_frame_t *frame, const char *left, const char *right)
{
    if (!frame) {
        return;
    }
    if (left && frame->hint_left) {
        lv_label_set_text(frame->hint_left, left);
    }
    if (right && frame->hint_right) {
        lv_label_set_text(frame->hint_right, right);
    }
}

void ui_frame_load(ui_frame_t *frame)
{
    if (!frame || !frame->screen) {
        return;
    }
    s_status_frame = frame;
    lv_screen_load(frame->screen);
}

void ui_frame_set_status_time(ui_frame_t *frame, bool enable)
{
    if (frame) {
        frame->status_time = enable;
    }
}

void ui_kit_refresh_status(void)
{
    ui_frame_t *frame = s_status_frame;
    if (!frame) {
        return;
    }

    if (frame->status_time) {
        char text[8];
        ui_frame_set_status_mid(frame, svc_time_format_time(text, sizeof(text))
                                           ? text : UI_TXT_UNSET_TIME);
    }

    char text[12];
    const int soc = app_power_soc();
    if (soc < 0) {
        snprintf(text, sizeof(text), "%s", UI_TXT_VALUE_UNSET);
    } else {
        snprintf(text, sizeof(text), "%d%%", soc);
    }
    ui_frame_set_status(frame, NULL, text);
}

// ---------------------------------------------------------------------------
// 列表
// ---------------------------------------------------------------------------
// 按选中状态刷新一行的底色与三层文字颜色。
static void apply_row_style(ui_list_t *list, int visible_index, bool selected)
{
    lv_obj_t *row = list->rows[visible_index];

    lv_obj_set_style_bg_opa(row, selected ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(UI_FG), 0);

    lv_obj_set_style_bg_color(list->dots[visible_index],
                              lv_color_hex(selected ? UI_INVERSE_FG : UI_FG), 0);
    lv_obj_set_style_text_color(list->labels[visible_index],
                                lv_color_hex(selected ? UI_INVERSE_FG : UI_FG), 0);
    lv_obj_set_style_text_color(list->values[visible_index],
                                lv_color_hex(selected ? UI_INVERSE_FG : UI_FG_DIM), 0);
}

// 右值聚焦框。边框在对象内部绘制，所以宽度固定 72px 的右值列不会因此移位。
static void apply_value_focus(ui_list_t *list)
{
    for (int i = 0; i < UI_ROWS_VISIBLE; ++i) {
        lv_obj_t *value = list->values[i];
        if (!value) {
            continue;
        }

        const uint16_t index = (uint16_t)(list->top + i);
        const bool focused = (list->value_focus >= 0) &&
                             (index == (uint16_t)list->value_focus) &&
                             (index < list->count);

        lv_obj_set_style_border_width(value, focused ? 2 : 0, 0);
        lv_obj_set_style_border_color(value, lv_color_hex(index == list->selected ? UI_INVERSE_FG : UI_FG), 0);
        lv_obj_set_style_border_opa(value, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_all(value, focused ? 2 : 0, 0);
    }
}

static void show_obj(lv_obj_t *obj, bool visible)
{
    if (!obj) {
        return;
    }
    if (visible) {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    }
}

void ui_list_create(ui_list_t *list, lv_obj_t *parent,
                    const ui_list_item_t *items, uint16_t count)
{
    if (!list || !parent || !items) {
        return;
    }
    memset(list, 0, sizeof(*list));
    list->parent = parent;
    list->count = (count > UI_LIST_MAX_ITEMS) ? (uint16_t)UI_LIST_MAX_ITEMS : count;
    list->value_focus = -1;     // memset 后是 0，会被当成"第 0 项聚焦"，必须显式清掉
    s_active_list = list;

    for (uint16_t i = 0; i < list->count; ++i) {
        list->items[i] = items[i];
    }

    for (int i = 0; i < UI_ROWS_VISIBLE; ++i) {
        const int y = UI_LIST_TOP_PAD + i * (UI_ROW_H + UI_ROW_GAP);

        lv_obj_t *row = lv_obj_create(parent);
        strip_defaults(row);
        lv_obj_set_pos(row, UI_MARGIN_X, y);
        lv_obj_set_size(row, UI_W - 2 * UI_MARGIN_X, UI_ROW_H);
        list->rows[i] = row;

        lv_obj_t *dot = lv_obj_create(row);
        strip_defaults(dot);
        lv_obj_set_size(dot, UI_DOT_D, UI_DOT_D);
        lv_obj_set_pos(dot, 0, (UI_ROW_H - UI_DOT_D) / 2);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(UI_FG), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        list->dots[i] = dot;

        lv_obj_t *name = ui_kit_label(row, "", UI_FONT_ROW, UI_FG);
        lv_obj_set_width(name, UI_LIST_NAME_W);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, UI_LIST_TEXT_X, 0);
        list->labels[i] = name;

        lv_obj_t *value = ui_kit_label(row, "", UI_FONT_VALUE, UI_FG_DIM);
        lv_obj_set_width(value, UI_LIST_VALUE_W);
        lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_align(value, LV_ALIGN_RIGHT_MID, 0, 0);
        list->values[i] = value;

        if (i < UI_ROWS_VISIBLE - 1) {
            list->dividers[i] = ui_kit_divider(parent, y + UI_ROW_H);
        }
    }

    ui_list_refresh(list);
}

void ui_list_refresh(ui_list_t *list)
{
    if (!list || !list->rows[0]) {
        return;
    }

    list->top = ui_list_scroll_top(list->selected, list->count, UI_ROWS_VISIBLE);

    for (int i = 0; i < UI_ROWS_VISIBLE; ++i) {
        const uint16_t index = (uint16_t)(list->top + i);
        const bool exists = (index < list->count);

        if (exists) {
            const ui_list_item_t *item = &list->items[index];
            const bool has_value = (item->value != NULL) && (item->value[0] != '\0');

            if (has_value) {
                lv_label_set_text(list->values[i], item->value);
            }
            // 有右值时行名让出右值列，无右值时行名独占整行。
            // 这是公共组件的安全边距规则，页面不需要知道宽度怎么算。
            if (has_value == lv_obj_has_flag(list->values[i], LV_OBJ_FLAG_HIDDEN)) {
                show_obj(list->values[i], has_value);
                lv_obj_set_width(list->labels[i],
                                 has_value ? UI_LIST_NAME_W
                                           : (UI_W - 2 * UI_MARGIN_X - UI_LIST_TEXT_X));
            }
            lv_label_set_text(list->labels[i], item->label ? item->label : "");
        }
        show_obj(list->rows[i], exists);

        // 行间分割线只在"上下两行都存在"时显示，避免列表尾部出现悬空横线
        show_obj(list->dividers[i], exists && (uint16_t)(index + 1u) < list->count);

        apply_row_style(list, i, exists && (index == list->selected));
    }

    apply_value_focus(list);
}

void ui_list_move(ui_list_t *list, int delta)
{
    if (!list || delta == 0 || list->count == 0) {
        return;
    }

    // 首尾循环：首项再按上 = 末项，末项再按下 = 首项。
    // 只用于"移动选中项"；数值编辑与 ui_list_set_selected 仍用夹紧，
    // 免得亮度 100% 再按一下变成 10%。
    const int count = (int)list->count;
    int next = ((int)list->selected + delta) % count;
    if (next < 0) {
        next += count;
    }

    if ((uint16_t)next == list->selected) {
        return;         // 只有一项时原地不动
    }
    list->selected = (uint16_t)next;
    ui_list_refresh(list);
}

void ui_list_set_selected(ui_list_t *list, int index)
{
    if (!list) {
        return;
    }
    const uint16_t next = ui_list_clamp_index(index, list->count);
    if (next == list->selected && list->rows[0]) {
        return;
    }
    list->selected = next;
    ui_list_refresh(list);
}

int ui_list_selected(const ui_list_t *list)
{
    return list ? (int)list->selected : 0;
}

const ui_list_t *ui_kit_active_list(void)
{
    return s_active_list;
}

void ui_list_set_value_focus(ui_list_t *list, uint16_t index, bool on)
{
    if (!list) {
        return;
    }
    list->value_focus = on ? (int16_t)index : -1;
    apply_value_focus(list);
}

void ui_list_set_value(ui_list_t *list, uint16_t index, const char *value)
{
    if (!list || index >= list->count) {
        return;
    }
    list->items[index].value = value;

    if (index >= list->top && index < (uint16_t)(list->top + UI_ROWS_VISIBLE)) {
        const int visible_index = (int)(index - list->top);
        lv_label_set_text(list->values[visible_index], value ? value : "");
    }
}
