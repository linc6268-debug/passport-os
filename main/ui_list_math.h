// main/ui_list_math.h —— 列表索引与分页的纯计算（不依赖 LVGL）。
//
// 抽出来的理由：这是列表最容易出错、也最容易验证的部分。不引用 lvgl.h，
// 因此可以单独编译测试，也可以在启动时做一次自检（见 ui_list_math_selftest）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

// 把任意索引夹到 [0, count-1]。count == 0 时返回 0。
uint16_t ui_list_clamp_index(int index, uint16_t count);

// 选中项对应的首行索引（**逐行滚动**，不是按页跳）。
//
// 规则：选中项始终可见；它越过屏幕下沿时 top 只 +1，不跳一整页；
// top 最大为 count - visible（末项贴底，页内不出现空行）。
// 例（8 项、6 行）：sel 0–5 → top 0；sel 6 → top 1；sel 7 → top 2。
// count 或 visible 为 0 时返回 0。
// 【历史】原名 ui_list_page_top，曾按整页对齐（sel - sel % visible），已作废。
uint16_t ui_list_scroll_top(uint16_t selected, uint16_t count, uint16_t visible);

// 自检：逐条校验上面两个函数在边界值上的行为。
// 返回 true 表示全部通过；失败时不打印，由调用方决定如何记录。
bool ui_list_math_selftest(void);
