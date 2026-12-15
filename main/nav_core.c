// main/nav_core.c —— 导航栈纯逻辑 + 启动自检。
#include "nav_core.h"

#include <stddef.h>

void nav_core_reset(nav_stack_t *stack, const ui_page_t *root)
{
    if (!stack) {
        return;
    }
    stack->depth = 0;
    for (int i = 0; i < NAV_MAX_DEPTH; ++i) {
        stack->stack[i] = NULL;
    }
    if (root) {
        stack->stack[0] = root;
        stack->depth = 1;
    }
}

bool nav_core_push(nav_stack_t *stack, const ui_page_t *page)
{
    if (!stack || !page || stack->depth >= NAV_MAX_DEPTH) {
        return false;
    }
    stack->stack[stack->depth] = page;
    stack->depth = (uint8_t)(stack->depth + 1);
    return true;
}

const ui_page_t *nav_core_pop(nav_stack_t *stack)
{
    if (!stack || stack->depth <= 1) {
        return NULL;
    }
    stack->depth = (uint8_t)(stack->depth - 1);
    return stack->stack[stack->depth - 1];
}

const ui_page_t *nav_core_replace(nav_stack_t *stack, const ui_page_t *page)
{
    if (!stack || !page || stack->depth == 0) {
        return NULL;
    }
    stack->stack[stack->depth - 1] = page;
    return page;
}

const ui_page_t *nav_core_top(const nav_stack_t *stack)
{
    if (!stack || stack->depth == 0) {
        return NULL;
    }
    return stack->stack[stack->depth - 1];
}

uint8_t nav_core_depth(const nav_stack_t *stack)
{
    return stack ? stack->depth : 0;
}

// ---------------------------------------------------------------------------
// 自检（目标机启动跑一次，与本项目其他纯逻辑模块一致）
// ---------------------------------------------------------------------------
bool nav_core_selftest(void)
{
    static const ui_page_t P0 = { .id = "p0" };
    static const ui_page_t P1 = { .id = "p1" };
    static const ui_page_t P2 = { .id = "p2" };
    static const ui_page_t P3 = { .id = "p3" };
    static const ui_page_t P4 = { .id = "p4" };

    nav_stack_t s;

    // 空栈边界
    nav_core_reset(&s, NULL);
    if (nav_core_depth(&s) != 0 || nav_core_top(&s) != NULL || nav_core_pop(&s) != NULL) {
        return false;
    }
    if (nav_core_replace(&s, &P0) != NULL) {
        return false;                  // 空栈不能 replace
    }

    // 根页 + 满栈
    nav_core_reset(&s, &P0);
    if (nav_core_depth(&s) != 1 || nav_core_top(&s) != &P0) {
        return false;
    }
    if (nav_core_pop(&s) != NULL || nav_core_depth(&s) != 1) {
        return false;                  // 根页拒绝出栈
    }
    if (!nav_core_push(&s, &P1) || !nav_core_push(&s, &P2) || !nav_core_push(&s, &P3)) {
        return false;
    }
    if (nav_core_depth(&s) != NAV_MAX_DEPTH || nav_core_top(&s) != &P3) {
        return false;
    }
    if (nav_core_push(&s, &P4)) {
        return false;                  // 第 5 层必须被拒绝
    }
    if (nav_core_depth(&s) != NAV_MAX_DEPTH || nav_core_top(&s) != &P3) {
        return false;                  // 拒绝后栈不变
    }

    // 逐层出栈
    if (nav_core_pop(&s) != &P2) {
        return false;
    }
    if (nav_core_pop(&s) != &P1) {
        return false;
    }
    if (nav_core_pop(&s) != &P0) {
        return false;
    }
    if (nav_core_pop(&s) != NULL || nav_core_depth(&s) != 1) {
        return false;
    }

    // replace 不改深度
    if (nav_core_replace(&s, &P2) != &P2) {
        return false;
    }
    if (nav_core_depth(&s) != 1 || nav_core_top(&s) != &P2) {
        return false;
    }

    return true;
}
