# P2.1 UI 公共组件

> 目标：把"每页都要重复画状态栏/提示栏/列表"这件事收敛成三个组件，页面只写内容。
> 约束：只用 LVGL 9.5 内置能力；所有尺寸/颜色来自 `ui_theme.h`；不引入图片资源。

---

## 1. 主题（`ui_theme.h` 扩展）

### 1.1 新增/确认的 token

```c
/* 字体 */
#define UI_FONT_STATUS (&lv_font_montserrat_14)
#define UI_FONT_BODY   (&lv_font_montserrat_20)
#define UI_FONT_ROW    (&lv_font_montserrat_24)
extern const lv_font_t ui_font_clock_64;      /* P2.4 生成的数字子集 */
#define UI_FONT_CLOCK  (&ui_font_clock_64)

/* 文字 */
#define UI_TXT_UNSET_TIME "--:--"
#define UI_TXT_UNSET_DATE "----/--/--"
#define UI_TXT_VALUE_UNSET "--"

/* 列表 */
#define UI_LIST_DOT_D 6
#define UI_LIST_TEXT_X 18        /* 圆点 + 间距 */

/* 状态栏右侧电量最长宽度，避免挤压标题 */
#define UI_STATUS_RIGHT_W 72
```

【决策】时钟字体用 `extern` 声明、单独 `.c` 定义，避免所有页面都链入 64 px 字形表；
只有 `page_home` 引用它，链接器按需保留。

### 1.2 字号与 64 px 的现实约束

【事实】LVGL 9.5 内置 Montserrat 最大 48 px，**没有 64 px**。

方案（P2.4 执行）：

1. 用 `lv_font_conv` 生成仅含 `0-9`、`:`、`-`、空格的 64 px 子集，4 bpp，
   输出 `main/ui_font_clock_64.c`，预计 3–6 KB Flash。
2. 若生成工具不可用，临时退回 `lv_font_montserrat_48`，并在文档记录偏差，
   不擅自改 UI 规范。

【待验证】64 px 在 240 px 宽屏上显示 `23:59` 的实际宽度（预计约 150–170 px），
以及行高对桌面布局的影响。

---

## 2. 组件一：页面框架 `ui_frame_t`

### 2.1 为什么存在

三个页面（锁屏、桌面、菜单）+ 两个二级页，都需要同一条 36 px 状态栏和 38 px 提示栏。
如果每页自己画，边距/字号/分割线迟早不一致，而且改一次规范要改五处。

### 2.2 结构

```c
typedef struct {
    lv_obj_t *screen;       /* 整屏，nav 负责销毁 */
    lv_obj_t *content;      /* 246 px 内容区，页面往这里加子对象 */
    lv_obj_t *status_left;
    lv_obj_t *status_right;
    lv_obj_t *hint_left;
    lv_obj_t *hint_right;
} ui_frame_t;
```

### 2.3 接口

```c
/* 创建整屏骨架：黑底、状态栏、两条分割线、提示栏、内容区。
 * 调用方必须已持 LVGL 锁；title 可为 NULL。 */
void ui_frame_create(ui_frame_t *frame, const char *title);

/* 只销毁 screen（子对象随之释放），并把结构体清零。调用方持锁。 */
void ui_frame_destroy(ui_frame_t *frame);

/* 更新状态栏左右文本；右侧通常由 nav 的 1 Hz tick 写入电量。
 * left/right 为 NULL 表示"该侧不变"，要清空传空字符串。 */
void ui_frame_set_status(ui_frame_t *frame, const char *left, const char *right);

/* 更新底部提示；NULL 语义同上（不变，而非留空）。 */
void ui_frame_set_hint(ui_frame_t *frame, const char *left, const char *right);

/* 加载到显示（lv_screen_load）。 */
void ui_frame_load(ui_frame_t *frame);
```

### 2.4 布局（与 `UI_DESIGN_SPEC.md` 对齐）

| 元素 | y | 高度 | 说明 |
| --- | ---: | ---: | --- |
| 状态栏 | 0 | 36 | 左标题 x=16，右值右对齐 x=-16 |
| 分割线 | 35 | 1 | x=16..224 |
| 内容区 | 36 | 246 | 页面自由使用 |
| 分割线 | 281 | 1 | x=16..224 |
| 提示栏 | 282 | 38 | 左右各 14 px |

【约束】状态栏右侧宽度固定 72 px，电量 `100%` 与 `--` 都能放下；标题不做滚动，
超长直接裁切（`LV_LABEL_LONG_CLIP`）。

---

## 3. 组件二：纵向列表 `ui_list_t`

### 3.1 为什么存在

菜单、设置、诊断页都是"最多 6 行、可选、超出可翻页"的同一结构（v0.1.2：行高 38、可见 6 行）。列表把选中反白、分页、
圆点、右对齐值这些细节封起来，页面只提供数据。

### 3.2 数据模型

```c
typedef struct {
    const char *label;   /* 不为 NULL */
    const char *value;   /* 可为 NULL；右对齐显示 */
} ui_list_item_t;

typedef struct {
    lv_obj_t *parent;                        /* 行对象直接挂在内容区，不额外建容器 */
    lv_obj_t *rows[UI_ROWS_VISIBLE];
    lv_obj_t *dividers[UI_ROWS_VISIBLE];     /* 最后一格恒为 NULL */
    lv_obj_t *dots[UI_ROWS_VISIBLE];
    lv_obj_t *labels[UI_ROWS_VISIBLE];
    lv_obj_t *values[UI_ROWS_VISIBLE];
    ui_list_item_t items[UI_LIST_MAX_ITEMS]; /* 只复制指针，不复制字符串 */
    uint16_t count;
    uint16_t selected;
    uint16_t top;
} ui_list_t;
```

【修订】原稿用 `const ui_list_item_t *items` 直接指向调用方数组，但 `ui_list_set_value`
需要改 value 指针，const 指针做不到。实现改为把 `ui_list_item_t`（两个指针，8 B）复制
进固定容量 `UI_LIST_MAX_ITEMS = 12` 的数组，字符串本身仍不复制。代价 96 B/列表。
行间分割线指针新增 `dividers[]`，用于列表尾部隐藏时同步隐藏横线。

【决策】列表**不复制字符串**。菜单项都是字符串常量；动态内容（如设置值）由页面
维护一块 `char value_buf[N][16]`，把指针交给列表。这样列表零堆分配。

### 3.3 接口

```c
/* 在父对象（通常是 frame.content）顶部创建列表。
 * 行数固定为 UI_ROWS_VISIBLE；count 可大于 5，内部按页滚动。调用方持锁。 */
void ui_list_create(ui_list_t *list, lv_obj_t *parent,
                    const ui_list_item_t *items, uint16_t count);

/* 选中项移动；首尾循环（首项向上到末项）。 */
void ui_list_move(ui_list_t *list, int delta);

/* 直接定位（用于恢复页面状态）。越界会被夹到合法范围。 */
void ui_list_set_selected(ui_list_t *list, int index);

int  ui_list_selected(const ui_list_t *list);

/* 数据变化后重绘当前可见页（设置页改值、电量刷新等）。 */
void ui_list_refresh(ui_list_t *list);

/* 只更新某一项的 value 指针并重绘（避免整表刷新）。 */
void ui_list_set_value(ui_list_t *list, uint16_t index, const char *value);
```

### 3.4 分页规则（纯逻辑，可主机测试）

```
top = clamp(selected - selected % UI_ROWS_VISIBLE, 0, max(0, count - UI_ROWS_VISIBLE))
```

即"按整页跳转"，不做像素滚动。第 6 项选中时 top 从 0 变 5，整页切换。

抽成 `ui_list_math.c`：

```c
uint16_t ui_list_clamp_index(int index, uint16_t count);
uint16_t ui_list_scroll_top(uint16_t selected, uint16_t count, uint16_t visible);  /* 逐行滚动，v0.1.3 */
```

【决策】这两个函数不依赖 LVGL，P2.1 用 `cc` 直接编译测试（与官方 `ui_pixel_math` 同法）。

### 3.5 视觉细节

| 项 | 规则 |
| --- | --- |
| 行高 | 44 px + 1 px 分割线（共 45） |
| 圆点 | 6 px 实心，x=0，垂直居中；选中时变黑（白底） |
| 主文字 | 24 px，x=18，左对齐，宽 108 px，超长裁切 |
| 右值 | 20 px，右对齐，宽 76 px，颜色 `UI_FG_DIM`（选中时黑） |

【修订】原稿写 112 / 80，两者相加 18+112+80 = 210 > 行宽 208，实际会互相压盖 2 px。
实现改为 108 / 76（合计 202，留 6 px 间隙），字号与对齐不变。
| 选中 | 整行白底、文字黑、圆点黑 |
| 未选中 | 透明底、白字、暗色值 |

【待验证】24 px 文字在 44 px 行内的垂直居中偏差；P2.1 上板后用截图微调 1–2 px。

---

## 4. 组件三：分割线与文字

```c
lv_obj_t *ui_kit_divider(lv_obj_t *parent, int y);
lv_obj_t *ui_kit_label(lv_obj_t *parent, const char *text,
                       const lv_font_t *font, uint32_t color);
```

- `ui_kit_divider` 生成 1 px 高、`x=16..224`、白色实心对象。
- `ui_kit_label` 统一设置 `LV_LABEL_LONG_CLIP`、字体、颜色，避免每页重复四行样式代码。

【决策】不封装"按钮""卡片""图标"。P2 没有这些元素，提前做只会增加维护面。

---

## 5. 生命周期与所有权

| 对象 | 创建者 | 销毁者 | 备注 |
| --- | --- | --- | --- |
| `ui_frame_t.screen` | 页面 `on_create` | `nav` 调 `page->on_destroy` → 页面调 `ui_frame_destroy` | 一次只存在一个 |
| 列表对象 | 页面（挂在 `frame.content`） | 随 screen 一起释放 | 页面不单独删列表 |
| `items` 数组 | 页面（静态 const） | 不释放 | 生命周期 ≥ 页面 |
| `value_buf` | 页面静态数组 | 不释放 | 固定长度，零堆分配 |

【约束】页面销毁后必须把 `ui_list_t`/`ui_frame_t` 清零（`memset` 或重新赋值），
否则下次 `create` 会拿旧指针做 `lv_obj_delete`，必崩。

---

## 6. 内存与对象数（已实测）

| 组件 | LVGL 对象数 | 实测堆影响 |
| --- | ---: | --- |
| `ui_frame` | 8（screen + 状态容器 + 标题 + 电量 + 线 + 内容区 + 线 + 提示容器 + 提示 2） | 与 P1 同结构，未单独拆分测量 |
| 列表 5 行 | 24（5 行 + 5 点 + 5 名 + 5 值 + 4 线） | 同上 |
| 诊断页合计 | **34**（含 screen，启动日志实测） | free −0.4 KB，largest 不变 |

【修订】原稿写"27–31 个对象"，漏算了三个容器对象（状态栏、提示栏、内容区）。
实测 34 个，与 P1 的 33 个基本持平（P2.1 新增了内容区容器）。

实测数据（`page_diag` 首帧，见 `docs/phase2/P2.1_REPORT.md`）：

| 指标 | P1 | P2.1 |
| --- | ---: | ---: |
| 首帧 free / largest | 248.3 / 116.0 KB | 247.9 / 116.0 KB |
| 电量就绪后 free / largest | 245.4 / 112.0 KB | 245.0 / 112.0 KB |

结论：把页面拆成 frame + list **没有增加可观测的堆压力**，
对象数从 33 变 34，`largest` 完全不变。

【待验证】页面切换（P2.2）时的释放是否彻底，需 100 次往返后看 `largest`。

---

## 7. 使用示例（伪代码，P2.2 实装）

```c
static ui_frame_t s_frame;
static ui_list_t  s_list;
static const ui_list_item_t ITEMS[] = {
    { "SETTINGS",  NULL },
    { "DIAGNOSTICS", NULL },
};

static void on_create(void) {
    ui_frame_create(&s_frame, "MENU");
    ui_frame_set_hint(&s_frame, "UP/DOWN: MOVE", "OK: OPEN");
    ui_list_create(&s_list, s_frame.content, ITEMS, 2);
    ui_frame_load(&s_frame);
}

static void on_key(app_key_t key, app_ev_t ev) {
    if (ev == APP_EV_LONG && key == APP_KEY_UP) { nav_pop(); return; }
    if (ev == APP_EV_CLICK && (key == APP_KEY_UP || key == APP_KEY_DOWN))
        ui_list_move(&s_list, key == APP_KEY_UP ? -1 : +1);
}
```

---

## 8. 禁止事项

1. 页面不得自己画状态栏/提示栏，也不得修改 `frame` 内部对象。
2. 页面不得保存其他页面创建的 `lv_obj_t *`。
3. 列表项字符串必须是常量或页面自有缓冲，不得指向已销毁页面的数据。
4. 不得在列表里放图片、图标、彩色元素——违反 UI 规范。
5. 不得为"未来可能的网格/卡片"预留参数；需要时再加。

---

## 9. P2.1 验收（实测结果，2026-12-12）

| 项 | 状态 | 依据 |
| --- | --- | --- |
| `idf.py build` 0 warning | **PASS** | 退出码 0，`warning:` 计数 0 |
| `ui_list_math` 边界用例 | **PASS** | 本机无主机 C 编译器，改为目标机启动自检：11 组边界（count=0/1/5/6/12，visible=0）`ui_list_math 自检: PASS` |
| 诊断页 5 行数据与 P1 一致 | **PASS（代码等价）** | 行名/顺序/数据来源不变；见 `page_diag.c` |
| 状态栏/提示栏位置与规范一致 | **代码核对通过，观感 NOT RUN** | 36/38/246/44 全部取自 `ui_theme.h`；四角裁切需目视 |
| UP/DOWN 移动选中 | **PASS（首尾循环）** | 菜单 2 项时首项按上→末项；设置 5 项时首项按上→关于、末项按下→亮度 |
| 单页对象数 ≤ 31 | **未达标：实测 34** | 原估计漏算 3 个容器；改为记录实测值 |
| `largest` 下降 ≤ 6 KB | **PASS：下降 0 KB** | 116.0 KB（P1）→ 116.0 KB（P2.1） |

【说明】"≤31 对象"是设计期的估算指标，不是需求。实测 34 与 P1 的 33 相差 1，
内存无可见变化，故按实测记录而不改代码硬凑。

---

## 11. P2.5/P2.6 增补：数值聚焦与测试可见性

| 能力 | 接口 | 说明 |
| --- | --- | --- |
| 数值聚焦方框 | `ui_list_set_value_focus(list, index, on)` | 2 px 边框画在右值对象内部，不改变布局；颜色随行状态取反 |
| 选中项移动 | `ui_list_move(list, ±1)` | **首尾循环**；`ui_list_set_selected` 仍夹紧（用于恢复） |
| 测试可见性 | `ui_kit_active_list()` | 返回最近创建的列表，调试固件据此在 STATUS 里报告 `sel` |

`ui_kit_active_list()` 只在调试构建里被 `dbg_console.c` 使用；正式固件不读它，
但它让"选中项"成为可断言的状态——P2.5 两次误操作正是缺少这个信息造成的。
