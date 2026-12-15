// main/nav_core.h —— 导航栈的纯逻辑（不依赖 LVGL，可单独自检）。
//
// 只回答"现在是第几层、上一页是谁、还能不能再进一层"，
// 不碰任何 lv_obj_t，也不调用页面的钩子。真正的销毁/创建在 nav.c。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "ui_page.h"

// 页面栈最大深度（含根页）。HOME→MENU→SETTINGS 即 3 层，留 1 层余量。
#define NAV_MAX_DEPTH 4

typedef struct {
    const ui_page_t *stack[NAV_MAX_DEPTH];
    uint8_t depth;
} nav_stack_t;

// 重置为"只有根页"。root 可为 NULL（空栈，仅测试用）。
void nav_core_reset(nav_stack_t *stack, const ui_page_t *root);

// 入栈。栈满或 page 为空返回 false，栈不变。
bool nav_core_push(nav_stack_t *stack, const ui_page_t *page);

// 出栈，返回"出栈后位于栈顶的页面"。
// 已在根页（depth <= 1）时拒绝出栈并返回 NULL——根页永不退出。
const ui_page_t *nav_core_pop(nav_stack_t *stack);

// 替换栈顶，深度不变。返回被替换后的栈顶（即 page）。空栈返回 NULL。
const ui_page_t *nav_core_replace(nav_stack_t *stack, const ui_page_t *page);

const ui_page_t *nav_core_top(const nav_stack_t *stack);
uint8_t nav_core_depth(const nav_stack_t *stack);

// 自检：深度上限、根页拒绝出栈、replace 不改深度、空栈边界。
bool nav_core_selftest(void);
