// main/ui_page.h —— 页面契约。
//
// 为什么存在：
//   导航层需要知道"一个页面能做什么"，但不应知道任何具体页面。
//   页面只需填这张表，彼此之间不许 include、不许持有对方的 lv_obj_t*。
//
// 线程规则（重要）：
//   **四个钩子全部在持有 LVGL 锁的上下文里被调用**，页面内部不得再加锁。
//   - on_create / on_destroy / on_key：由 nav 在 nav_handle_key 的临界区内调用；
//   - on_tick：由 nav 的 1Hz lv_timer 触发，而 esp_lvgl_port 的
//     lv_timer_handler() 本身就在 lvgl_port_lock 内，因此同样已持锁。
//
// 生命周期：
//   create 会被调用"每次进入该页"（不是只调一次），destroy 在每次离开时调用。
//   因此页面必须能把静态状态从零重建一次，且 destroy 后所有指针清零。
#pragma once

#include "app_input.h"   // app_key_t / app_ev_t

typedef struct ui_page {
    const char *id;                                  // 日志用短标识，常量字符串
    void (*on_create)(void);                         // 建 frame 并 load；可为 NULL
    void (*on_destroy)(void);                        // 销毁 frame；可为 NULL
    void (*on_key)(app_key_t key, app_ev_t ev);      // 本页按键语义；可为 NULL
    void (*on_tick)(void);                           // 每秒一次，用于刷新；可为 NULL

    // "返回"钩子（OK 长按）。**定义时由页面自行收尾并调用 nav_pop()**，nav 不再自动出栈。
    // 用于"取消编辑并恢复原值"这类必须拦在出栈之前的逻辑；未定义时 nav 直接出栈。
    // 在 nav_handle_key 的临界区内被调用，因此同样不得再加 LVGL 锁。
    void (*on_back)(void);
} ui_page_t;
