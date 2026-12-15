// main/ui_list_math.c —— 列表分页纯逻辑 + 启动自检。
#include "ui_list_math.h"

uint16_t ui_list_clamp_index(int index, uint16_t count)
{
    if (count == 0u) {
        return 0u;
    }
    if (index < 0) {
        return 0u;
    }
    if (index >= (int)count) {
        return (uint16_t)(count - 1u);
    }
    return (uint16_t)index;
}

uint16_t ui_list_scroll_top(uint16_t selected, uint16_t count, uint16_t visible)
{
    if (count == 0u || visible == 0u) {
        return 0u;
    }

    const uint16_t sel = (selected >= count) ? (uint16_t)(count - 1u) : selected;
    const uint16_t max_top = (count > visible) ? (uint16_t)(count - visible) : 0u;

    // 逐行：选中项未越过下沿时首屏不动；越过时 top 只跟到"选中项贴底"，
    // 再被 max_top 夹紧到最后一屏 —— 于是永远满屏，且滚动每次只走一行。
    uint16_t top = (sel < visible) ? 0u : (uint16_t)(sel - visible + 1u);
    return (top > max_top) ? max_top : top;
}

// ---------------------------------------------------------------------------
// 自检
//
// 本项目没有可用的主机 C 编译器（只有 ESP-IDF 的 riscv32 交叉工具链），
// 因此把"主机单测"落成"目标机启动自检"：同样的 C 代码、真实的整数行为、
// 每次开机跑一次，耗时约微秒级。失败时由调用方打 ERROR 日志。
// ---------------------------------------------------------------------------
typedef struct {
    int index;
    uint16_t count;
    uint16_t want;
} clamp_case_t;

typedef struct {
    uint16_t selected;
    uint16_t count;
    uint16_t visible;
    uint16_t want;
} top_case_t;

bool ui_list_math_selftest(void)
{
    static const clamp_case_t CLAMP[] = {
        { -3,  0, 0 },
        {  0,  0, 0 },
        { -1,  6, 0 },
        {  0,  6, 0 },
        {  5,  6, 5 },
        {  6,  6, 5 },
        { 99,  6, 5 },
        { 11, 12, 11 },
    };

    static const top_case_t TOP[] = {
        {  0,  0, 5, 0 },   // 空列表
        {  0,  1, 5, 0 },   // 只有一项
        {  4,  5, 5, 0 },   // 恰好一屏
        {  0,  6, 5, 0 },   // 不足一屏不滚动
        {  5,  6, 5, 1 },   // 末项贴底（top = count - visible）
        {  4, 12, 5, 0 },   // 第一屏内不动
        {  5, 12, 5, 1 },   // 越过下沿 → top 只 +1（逐行，不是跳一整页）
        {  6, 12, 5, 2 },
        {  9, 12, 5, 5 },
        { 10, 12, 5, 6 },
        { 11, 12, 5, 7 },   // 末项贴底
        {  5,  8, 6, 0 },   // 用户例子：8 项 6 行
        {  6,  8, 6, 1 },
        {  7,  8, 6, 2 },   // 永远满屏，末项贴底，不出现"上面 2 项 + 4 行空"
        { 11, 12, 0, 0 },   // visible == 0 不得除零
    };

    for (unsigned i = 0; i < sizeof(CLAMP) / sizeof(CLAMP[0]); ++i) {
        if (ui_list_clamp_index(CLAMP[i].index, CLAMP[i].count) != CLAMP[i].want) {
            return false;
        }
    }

    for (unsigned i = 0; i < sizeof(TOP) / sizeof(TOP[0]); ++i) {
        if (ui_list_scroll_top(TOP[i].selected, TOP[i].count, TOP[i].visible) != TOP[i].want) {
            return false;
        }
    }

    return true;
}
