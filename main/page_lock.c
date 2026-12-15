// main/page_lock.c —— 锁屏：与桌面同一套时钟块，只换提示。
//
// 交互全部由 nav 处理：锁屏期间**任意键短按 = 解锁并进入菜单**；长按不参与。
// 所以本页没有 on_key —— 这是刻意的，避免"锁屏页自己判断解锁"与全局规则分叉。
//
// 锁屏是系统级状态，不进导航栈：反复锁/解锁不会让栈深增长。
#include "page_lock.h"

#include "ui_clock.h"
#include "ui_kit.h"
#include "ui_theme.h"

#include <string.h>

static ui_frame_t s_frame;
static ui_clock_t s_clock;
static bool s_created;

static void on_create(void)
{
    if (s_created) {
        return;
    }
    ui_frame_create(&s_frame, "已锁定");
    ui_frame_set_status_time(&s_frame, false);
    ui_frame_set_hint(&s_frame, "任意键", "解锁进菜单");
    ui_clock_create(&s_clock, s_frame.content);
    ui_frame_load(&s_frame);
    s_created = true;
}

static void on_destroy(void)
{
    if (!s_created) {
        return;
    }
    ui_clock_destroy(&s_clock);
    ui_frame_destroy(&s_frame);
    s_created = false;
}

static void on_tick(void)
{
    if (s_created) {
        ui_clock_refresh(&s_clock);
    }
}

const ui_page_t page_lock_page = {
    .id = "lock",
    .on_create = on_create,
    .on_destroy = on_destroy,
    .on_key = NULL,     // 锁屏期间按键由 nav 统一拦截
    .on_tick = on_tick,
};

#ifdef PASSPORT_SLEEP_PROBE
void page_lock_probe_result(const char *source, const char *duration)
{
    if (s_created) ui_frame_set_hint(&s_frame, source, duration);
}
#endif
