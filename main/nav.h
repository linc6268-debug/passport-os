// main/nav.h —— 页面导航（唯一的"当前是哪一页"的持有者）。
//
// 为什么存在：
//   P1 只有一页，页面函数可以直接被 main 调用。多页之后必须集中管理栈、
//   生命周期与按键路由，否则页面之间会互相调用、互相持有对象。
//
// 线程规则：
//   **除 nav_handle_key() 之外，所有 nav_* 函数都假定调用方已持有 LVGL 锁。**
//   nav_handle_key 是输入入口，自己取锁，并把整条 on_key 链包在同一个临界区里。
//   nav_start 由 main 在启动时持锁调用。
//
// 单页存活策略：
//   同一时刻只有一个 lv_screen 存在。push 先 on_destroy 当前页，再 on_create 新页；
//   pop 先销毁本页，再重建父页。因此页面必须能从零重建（不能用"上次的对象"）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ui_page.h"

// 以 root 为根页启动导航，并创建 1Hz 心跳定时器。重复调用无效。
void nav_start(const ui_page_t *root);

// 注册锁屏页。锁屏是系统级状态，不进导航栈；未注册时 nav_lock() 无效。
void nav_set_lock_page(const ui_page_t *lock_page);

// 立即锁屏：销毁当前页、显示锁屏页，**导航栈保持不变**。
// 熄屏时由 svc_power 的事件触发，也可由页面按 UP 长按调用。
void nav_lock(void);

// 解锁：清空栈回根页（菜单）。锁屏不进栈，所以反复锁/解锁不会让深度增长。
void nav_unlock(void);

bool nav_is_locked(void);

// 已执行过的 UI 刷新心跳次数（页面 on_tick + 状态栏）。
// STANDBY 时心跳只跑电源状态机、不刷 UI，因此该计数冻结——回归测试据此
// 断言"待机期间没有 UI 刷新（也就没有 SPI 像素传输）"。
uint32_t nav_ui_ticks(void);

// 进入下一层。栈满（NAV_MAX_DEPTH）返回 false，当前页保持不变。
bool nav_push(const ui_page_t *page);

// 返回上一层。已在根页返回 false。
bool nav_pop(void);

// 替换当前页，深度不变。
void nav_replace(const ui_page_t *page);

// 输入入口：自己取锁 → 路由 → 释放锁。
// 全局约定：UP 长按 = 锁屏；OK 长按 = 返回上一层（根页不响应）；
// 锁屏下**任意键短按** = 解锁回菜单（熄屏时的第一下只负责亮屏）。
void nav_handle_key(app_key_t key, app_ev_t ev);

const ui_page_t *nav_current(void);
uint8_t nav_depth(void);
