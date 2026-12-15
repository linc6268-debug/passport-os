// main/ui_kit.h —— 可复用的页面骨架与纵向列表。
//
// 为什么存在：
//   锁屏/桌面/菜单/设置/诊断都需要同一条 36px 状态栏、一条 38px 提示栏、
//   以及"5 行 + 圆点 + 右值 + 选中反白"的列表。若每页各画一遍，
//   边距和字号迟早不一致，改一次规范要改五处。
//
// 线程规则（重要）：
//   本文件所有函数都**假定调用方已持有 LVGL 锁**，内部不再加锁。
//   这样一次按键/一次 tick 的整条 UI 更新只进出临界区一次，
//   而不是每个 set_text 都锁一次。调用点见 main.c 的 ui_lock()。
//
// 所有权：
//   frame 拥有 screen 及其所有子对象；destroy 后必须视为全零，不可复用旧指针。
//   列表不复制字符串，只复制 ui_list_item_t 指针数组，调用方保证字符串生命周期。
#pragma once

#include "lvgl.h"
#include "ui_theme.h"

#include <stdbool.h>
#include <stdint.h>

// 列表最多容纳的项数。12 项 = 2.4 屏，足够菜单与设置使用；超出部分被忽略。
#define UI_LIST_MAX_ITEMS 12

// ---------------------------------------------------------------------------
// 页面骨架
// ---------------------------------------------------------------------------
typedef struct {
    lv_obj_t *screen;        // 整屏，由本模块创建/销毁
    lv_obj_t *content;       // 246px 内容区，页面往这里加子对象
    lv_obj_t *status_left;   // 状态栏左侧（页面标题）
    lv_obj_t *status_mid;    // 状态栏中段（时间，P2.3 起）
    lv_obj_t *status_right;  // 状态栏右侧（电量等）
    lv_obj_t *hint_left;     // 提示栏左侧
    lv_obj_t *hint_right;    // 提示栏右侧
    bool status_time;        // 状态栏中段是否显示时间（桌面/锁屏已有大时钟，故关闭）
} ui_frame_t;

// 创建整屏骨架（黑底、状态栏、两条分割线、内容区、提示栏）。title 可为 NULL。
void ui_frame_create(ui_frame_t *frame, const char *title);

// 销毁 screen（子对象随之释放）并把结构体清零。
void ui_frame_destroy(ui_frame_t *frame);

// 更新状态栏文本。传 NULL 表示"该侧保持不变"，要清空请传空字符串。
// 这样 1Hz tick 只写右侧电量时不会碰左侧标题。
void ui_frame_set_status(ui_frame_t *frame, const char *left, const char *right);

// 更新状态栏中段（时间）。NULL 表示不变。
void ui_frame_set_status_mid(ui_frame_t *frame, const char *text);

// 更新底部提示文本。NULL 语义同 set_status。
void ui_frame_set_hint(ui_frame_t *frame, const char *left, const char *right);

// 加载到显示（lv_screen_load），并把它登记为"当前页面"供状态栏统一刷新。
void ui_frame_load(ui_frame_t *frame);

// 状态栏中段是否显示时间。默认 true；桌面与锁屏应在 create 后关掉。
void ui_frame_set_status_time(ui_frame_t *frame, bool enable);

// 统一刷新"当前页面"的状态栏（时间 + 电量）。由 nav 的 1Hz 心跳调用，
// **页面不得自己再写状态栏**，否则会出现两处数据源。
void ui_kit_refresh_status(void);

// ---------------------------------------------------------------------------
// 纵向列表
// ---------------------------------------------------------------------------
typedef struct {
    const char *label;   // 行名，不可为 NULL
    const char *value;   // 右对齐行值，可为 NULL（显示为空）
} ui_list_item_t;

typedef struct {
    lv_obj_t *parent;                        // 行对象直接挂在内容区，不额外建容器
    lv_obj_t *rows[UI_ROWS_VISIBLE];
    lv_obj_t *dividers[UI_ROWS_VISIBLE];     // dividers[UI_ROWS_VISIBLE-1] 恒为 NULL
    lv_obj_t *dots[UI_ROWS_VISIBLE];
    lv_obj_t *labels[UI_ROWS_VISIBLE];
    lv_obj_t *values[UI_ROWS_VISIBLE];
    ui_list_item_t items[UI_LIST_MAX_ITEMS]; // 只复制指针，不复制字符串
    uint16_t count;
    uint16_t selected;
    uint16_t top;
    int16_t value_focus;                     // 右值被"聚焦编辑"的项索引，-1 = 无
} ui_list_t;

// 在 parent（通常是 frame.content）内创建列表。count 可大于可见行数，按整页滚动。
void ui_list_create(ui_list_t *list, lv_obj_t *parent,
                    const ui_list_item_t *items, uint16_t count);

// 上下移动选中项，**首尾循环**：首项再向上到末项，末项再向下到首项。
// 注意：数值编辑（亮度/时区/校时字段）不循环，到边界就停——100% 再按上不该跳到 10%。
void ui_list_move(ui_list_t *list, int delta);

// 直接定位选中项，越界会被夹到合法范围。
void ui_list_set_selected(ui_list_t *list, int index);

int ui_list_selected(const ui_list_t *list);

// 按当前 selected/count 重排可见页与样式。
void ui_list_refresh(ui_list_t *list);

// 只改某一项的 value 指针；该行可见时立即更新文本，不整表刷新。
void ui_list_set_value(ui_list_t *list, uint16_t index, const char *value);

// 给某一项的右值加/去"编辑聚焦框"（2px 描边 + 内缩）。
//
// 为什么需要：就地编辑时，行反白只表示"选中了这一行"，不表示"上下键在调这个数"。
// 把右值单独框起来，用户才看得出此刻调整的是数值而不是移动列表。
// 边框画在对象内部（LVGL 的 border 占对象自身尺寸），所以不会挤动文字或改变布局。
// 颜色随行状态取反：反白行（白底）用黑框，普通行用白框。
void ui_list_set_value_focus(ui_list_t *list, uint16_t index, bool on);

// ---------------------------------------------------------------------------
// 基础元素
// ---------------------------------------------------------------------------
// 1px 白色实线，x 范围 16..224，y 相对 parent。
lv_obj_t *ui_kit_divider(lv_obj_t *parent, int y);

// 调试/测试用：返回最近创建的列表（当前每页最多一个）。
// 供串口 STATUS 报告选中索引，让自动化测试能断言"选中项"而不靠数按键次数。
const ui_list_t *ui_kit_active_list(void);

// 统一设置长文本裁切、字体与颜色的标签。
lv_obj_t *ui_kit_label(lv_obj_t *parent, const char *text,
                       const lv_font_t *font, uint32_t color);
