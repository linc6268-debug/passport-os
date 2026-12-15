// main/ui_clock.h —— 桌面与锁屏共用的大时钟块（日期 / 64px 时钟 / 星期）。
//
// 为什么单独成组件：锁屏页是它的主要使用者（锁屏与桌面都只有这一组内容）。
// 两页各画一遍的话，字号、间距、占位文本迟早会分叉；而这里只依赖 svc_time，
// 不依赖任何页面，因此可以放心复用。
//
// 线程规则：全部函数假定调用方已持 LVGL 锁。
#pragma once

#include "lvgl.h"

typedef struct {
    lv_obj_t *date;   // 20px，如 2026年12月12日
    lv_obj_t *time;   // 64px，如 04:35
    lv_obj_t *wday;   // 20px，如 星期六
} ui_clock_t;

// 在 parent（通常是 frame.content）内按 UI_CLOCK_* 常量排布并立即刷新一次。
void ui_clock_create(ui_clock_t *clock, lv_obj_t *parent);

// 销毁三块标签并把结构体清零（screen 由 frame 释放，这里只管自己的指针）。
void ui_clock_destroy(ui_clock_t *clock);

// 从 svc_time 读一次并更新文本；未校时时写占位符，不显示 1970。
void ui_clock_refresh(ui_clock_t *clock);
