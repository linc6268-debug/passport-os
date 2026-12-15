// main/ui_clock.c —— 时钟块实现。
//
// 只改文本、不重建对象：秒级刷新时不会产生新的 LVGL 对象，也不会闪烁。
#include "ui_clock.h"

#include "svc_time.h"
#include "ui_kit.h"
#include "ui_theme.h"

#include <string.h>

void ui_clock_create(ui_clock_t *clock, lv_obj_t *parent)
{
    if (!clock || !parent) {
        return;
    }
    memset(clock, 0, sizeof(*clock));

    clock->date = ui_kit_label(parent, "", UI_FONT_ROW, UI_FG);
    lv_obj_set_width(clock->date, UI_CLOCK_TEXT_W);
    lv_obj_set_style_text_align(clock->date, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(clock->date, UI_MARGIN_X, UI_CLOCK_DATE_Y);

    clock->time = ui_kit_label(parent, "", UI_FONT_CLOCK, UI_FG);
    lv_obj_set_width(clock->time, UI_CLOCK_TEXT_W);
    lv_obj_set_style_text_align(clock->time, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(clock->time, UI_MARGIN_X, UI_CLOCK_BIG_Y);

    clock->wday = ui_kit_label(parent, "", UI_FONT_ROW, UI_FG_DIM);
    lv_obj_set_width(clock->wday, UI_CLOCK_TEXT_W);
    lv_obj_set_style_text_align(clock->wday, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(clock->wday, UI_MARGIN_X, UI_CLOCK_WDAY_Y);

    ui_clock_refresh(clock);
}

void ui_clock_destroy(ui_clock_t *clock)
{
    if (!clock) {
        return;
    }
    clock->date = NULL;
    clock->time = NULL;
    clock->wday = NULL;
}

void ui_clock_refresh(ui_clock_t *clock)
{
    if (!clock || !clock->time) {
        return;
    }

    char buf[24];

    if (svc_time_format(buf, sizeof(buf), "%H:%M")) {
        lv_label_set_text(clock->time, buf);
    } else {
        lv_label_set_text(clock->time, UI_TXT_UNSET_TIME);
    }

    if (svc_time_format(buf, sizeof(buf), "%Y年%m月%d日")) {
        lv_label_set_text(clock->date, buf);
    } else {
        lv_label_set_text(clock->date, UI_TXT_UNSET_DATE);
    }

    const char *wday = svc_time_weekday();
    lv_label_set_text(clock->wday, wday ? wday : UI_TXT_UNSET_WDAY);
}
