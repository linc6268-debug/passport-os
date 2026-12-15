// main/ui_theme.h —— UI 设计规范（docs/UI_DESIGN_SPEC.md）的唯一常量来源。
//
// 规则：
//   页面与组件不得出现布局/颜色/字号字面量，只能引用本文件的宏。
//   修改视觉参数时只改这里，不逐页修改。
//
// 屏幕事实：240x320，ST7789P3，BSP 对最终帧统一套用 30px 圆角遮罩。
// 因此所有贴边元素都必须留出 UI_MARGIN_X = 16 的安全边距，否则会被圆角裁掉。
#pragma once

#include "lvgl.h"

// ---------------------------------------------------------------------------
// 几何
// ---------------------------------------------------------------------------
#define UI_W 240
#define UI_H 320
#define UI_RADIUS 30              // 仅文档说明；圆角由 BSP 遮罩实现，页面不画

#define UI_STATUS_H 36            // 顶部状态栏
#define UI_HINT_H 38              // 底部按键提示栏
#define UI_CONTENT_Y UI_STATUS_H
#define UI_CONTENT_H (UI_H - UI_STATUS_H - UI_HINT_H)   // 246

#define UI_MARGIN_X 16            // 左右内容边距；同时是圆角安全边距
#define UI_ROW_H 38               // 列表行高（20px 字行高 24，上下各留 7）
#define UI_ROW_GAP 1              // 行间分割线占用
#define UI_ROWS_VISIBLE 6         // 内容区可见行数（校时页 6 行可一屏全显）
#define UI_LIST_TOP_PAD 7         // 首行与状态栏分割线之间的留白（列表整体近似居中）

#define UI_LINE_W 1               // 分割线粗细
#define UI_DOT_D 6                // 可选列表项圆点直径
#define UI_DOT_GAP 12             // 圆点到文字的间距

// 列表行内部宽度分配（安全边距规则见 UI_DESIGN_SPEC §13）：
//   有右值时：文字起点 18 + 行名 108 + 行值 80 = 206（行宽 208，留 2px 容差）
//   无右值时：行名独占整行（208 - 18 = 190），避免长菜单项被裁断
#define UI_LIST_TEXT_X (UI_DOT_D + UI_DOT_GAP)   // 18
#define UI_LIST_NAME_W 108
#define UI_LIST_VALUE_W 80

// 状态栏右侧电量区固定宽度，保证 100% 与 -- 都不挤压左侧标题
#define UI_STATUS_RIGHT_W 72
#define UI_STATUS_MID_W 64       // 状态栏中段（P2.3 起放时间 HH:MM）
#define UI_HINT_RIGHT_W 80

// 编译期检查：5 行 + 4 条分割线必须放得进内容区，避免改参数时静默溢出。
#if (UI_LIST_TOP_PAD + UI_ROWS_VISIBLE * (UI_ROW_H + UI_ROW_GAP)) > UI_CONTENT_H
#error "UI: 可见行数超出内容区高度，请调整 UI_ROW_H / UI_ROWS_VISIBLE"
#endif

#if (UI_LIST_TEXT_X + UI_LIST_NAME_W + UI_LIST_VALUE_W) > (UI_W - 2 * UI_MARGIN_X)
#error "UI: 行内文字宽度超出列表行宽"
#endif

// ---------------------------------------------------------------------------
// 颜色（只有四个，见规范 §1.2）
// ---------------------------------------------------------------------------
#define UI_BG 0x000000            // 纯黑背景
#define UI_FG 0xFFFFFF            // 主文字/线/圆点/选中背景
#define UI_FG_DIM 0x9A9A9A        // 次要文字
#define UI_INVERSE_FG 0x000000    // 选中行文字（白底黑字）

// ---------------------------------------------------------------------------
// 字体（P2.4 起为中文界面：Noto Sans SC 子集 + 64px 数字子集）
//
// 三个字库都由 tools/gen_fonts.sh 从同一份 OFL 字体生成，只含实际用到的字形。
// 不要手改这三个 .c 文件；改文案后重跑脚本。
//   ui_font_cjk_14 —— 状态栏、提示栏、列表右值
//   ui_font_cjk_20 —— 列表行名、桌面日期/星期
//   ui_font_clock_64 —— 仅 0-9 : - 空格
// ---------------------------------------------------------------------------
extern const lv_font_t ui_font_cjk_14;
extern const lv_font_t ui_font_cjk_20;
extern const lv_font_t ui_font_clock_64;

#define UI_FONT_STATUS (&ui_font_cjk_14)
#define UI_FONT_BODY (&ui_font_cjk_14)
#define UI_FONT_ROW (&ui_font_cjk_20)
#define UI_FONT_VALUE (&ui_font_cjk_14)
#define UI_FONT_CLOCK (&ui_font_clock_64)

// ---------------------------------------------------------------------------
// 桌面 / 锁屏的时钟块（内容区 246px 内垂直排布）
// ---------------------------------------------------------------------------
// 行高取自生成的字库：cjk_20 = 24px、clock_64 = 49px（数字子集没有下伸部）。
// 三块从上到下：66..89 / 98..147 / 162..185，大时钟中心 122.5 ≈ 内容区中心 123。
#define UI_CLOCK_DATE_Y 66        // 日期（20px 字，行高 24）
#define UI_CLOCK_BIG_Y 98         // 大时钟（字号 64，行高 49）
#define UI_CLOCK_WDAY_Y 162       // 星期（20px 字，行高 24）
#define UI_CLOCK_TEXT_W (UI_W - 2 * UI_MARGIN_X)

// ---------------------------------------------------------------------------
// 占位文本（统一写法，避免各页自己发明；未校时时必须用这些）
// ---------------------------------------------------------------------------
#define UI_TXT_VALUE_UNSET "--"
#define UI_TXT_UNSET_TIME "--:--"
#define UI_TXT_UNSET_DATE "----年--月--日"
#define UI_TXT_UNSET_WDAY "---"
