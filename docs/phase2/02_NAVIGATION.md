# P2.2 页面导航与按键

> 目标：一个唯一的"当前页面"所有者，一套可预测的按键语义，一条输入路径。
> 本文先定契约与状态机，P2.2 再落代码。

---

## 1. 页面契约

```c
/* ui_page.h */
typedef struct page page_t;

struct page {
    const char *id;                          /* 仅用于日志/调试，如 "home" */
    void (*on_create)(void);                 /* 持锁；创建 screen 并 load */
    void (*on_destroy)(void);                /* 持锁；删除 screen、清空静态指针 */
    void (*on_key)(app_key_t key, app_ev_t ev);  /* 持锁；不得再加锁/阻塞 */
    void (*on_tick)(void);                   /* 可选；nav 的 1 Hz tick 调用 */
};
```

规则：

1. `on_create` 与 `on_destroy` 必须成对且幂等安全：`on_destroy` 后所有静态
   `lv_obj_t *` 置 `NULL`，下次 `on_create` 重新建。
2. `on_key` 只处理按键，不直接 `lv_screen_load` 其他页面；跳转统一走 `nav_*`。
3. `on_tick` 可选。**禁止**页面自建 `lv_timer` 做 1 Hz 刷新，统一由 nav 的
   单一 `lv_timer` 驱动（"统一管理常驻定时器"）。
4. 页面之间不得互相 include、不得互相持有 `lv_obj_t *`。

---

## 2. 导航接口

```c
/* nav.h */
void  nav_init(void);                       /* 建 1 Hz tick，复位栈 */
void  nav_start(const page_t *root);        /* 启动根页（LOCK） */
bool  nav_push(const page_t *page);         /* 入栈并切页；栈满/创建失败返回 false */
void  nav_pop(void);                        /* 销毁当前，重建上一页 */
void  nav_replace(const page_t *page);      /* 销毁当前，替换栈顶 */
void  nav_lock(void);                       /* 切到 LOCK，**栈不变**；UP 长按或熄屏触发 */
void  nav_unlock(void);                     /* 清栈回 MENU（根页，深度 1） */
bool  nav_is_locked(void);
const page_t *nav_current(void);
uint8_t nav_depth(void);

void  nav_handle_key(app_key_t key, app_ev_t ev);  /* app_input 的唯一出口 */
```

### 2.1 栈规则

- 深度上限 **4**。`MENU→SETTINGS→子页` 为 3 层，留一层余量。
- 栈内只存 `const page_t *`（静态描述符），**不存 LVGL 对象**。
- 同一时刻只有一个 `lv_screen` 存活（见 `00_P2_ARCHITECTURE.md` §10.1）。
- 栈满时 `nav_push` 返回 `false`，调用页面在提示栏短暂显示 `--`，不静默失败。

### 2.2 切换顺序（必须严格）

**push**（已持锁）：

```
1. cur->on_destroy()        删除当前 screen
2. page->on_create()        建新 screen 并 load
3. stack[++top] = page
```

**pop**（已持锁）：

```
1. cur->on_destroy()
2. top--
3. prev->on_create()        重建父页（状态由页面静态变量恢复）
4. 若 prev->on_create 失败 → 回退到栈内最近可创建的页面（根页 MENU），并记录错误
```

**replace**：`on_destroy` 当前 → `on_create` 目标 → 覆盖栈顶。

【决策】先销毁再创建，不保留旧 screen。理由：无 PSRAM，页面对象是主要峰值；
页面重建成本低（约 20–30 个对象）。代价是返回时看不到上一页的滚动位置，
由页面静态变量保存"选中项"来弥补。

---

## 3. 按键语义

### 3.1 全局表

| 按键 | 单击 | 长按 |
| --- | --- | --- |
| UP | 向上选择 | **锁屏**（保持亮屏；全局，从任意页生效） |
| DOWN | 向下选择 | 当前页选项（P2 未用，保留） |
| OK | 确认 / 进入 | **返回上一级** |

【决策】返回走 `OK 长按`，`UP 长按`改为系统级锁屏。由此 `OK 长按`不再保留给其他用途；
`DOWN 长按`与 `OK 长按`的系统快捷位置互换后，长按语义表已固定，P3 不再改动。

### 3.2 长按是否额外产生 CLICK

【事实】`button` 4.2.0 的状态机：长按达到阈值后进入 `PRESS_LONG_PRESS_UP_CHECK`，
释放时只发 `BUTTON_LONG_PRESS_UP` → `BUTTON_PRESS_UP` → `BUTTON_PRESS_END`，
**不会**再发 `BUTTON_SINGLE_CLICK`。单击只在"按下后未达长按阈值就释放"的路径产生。

【事实】BSP 的按键锁使按下事件晚约 40 ms、释放事件晚约 120 ms 上报
（`BSP_BTN_CONFIRM_MS` / `BSP_BTN_HOLD_MS`）。组件看到的是**缩短后**的按压时长。

【推论】组件判定的"500 ms 长按"对应物理按压约 **580 ms**；物理按压 500–580 ms
会被判为单击。这是延迟带来的边界效应，不是 bug。P2 不在 UI 上补偿，
只在文档与测试中记录该边界。

### 3.3 各页面按键表

| 页面 | UP 单击 | DOWN 单击 | OK 单击 | UP 长按 | DOWN 长按 | OK 长按 |
| --- | --- | --- | --- | --- | --- | --- |
| LOCK | **解锁 → MENU** | **解锁 → MENU** | **解锁 → MENU** | 无 | 无 | 无（长按不解锁） |
| MENU（根页） | 上移 | 下移 | 打开选中项 | 锁屏 | 无 | 无（已是根页） |
| SETTINGS（浏览） | 上移 | 下移 | 进入编辑 / 子页 | 锁屏 | 无 | 回 MENU |
| SETTINGS（编辑） | **数值 +**（时区 ±15 分钟） | **数值 −** | 确认并退出编辑 | 锁屏 | 无 | **取消编辑（留在本页）** |
| SET_CLOCK（浏览） | 上移 | 下移 | 选定字段 / 保存 | 锁屏 | 无 | 返回 SETTINGS |
| SET_CLOCK（编辑） | **字段 +** | **字段 −** | 完成该字段 | 锁屏 | 无 | **放弃该字段改动** |
| ABOUT | 上移 | 下移 | 无 | 锁屏 | 无 | 回 SETTINGS |
| DIAG | 上移 | 下移 | 计数 | 锁屏 | 无 | 回 MENU |

【决策·P2.4 修订】`UP 长按` 在任意页（锁屏除外）立即进 LOCK，**导航栈保持不变**；
锁屏是系统级状态，反复锁/解锁不会累加栈深。解锁统一清栈回根页菜单（深度 1），
再按注册的 unlock target 进一层到菜单（深度 2），因此长按一次即落在菜单页。
锁屏下**任意键短按**都是"解锁并进菜单"；长按一律无动作（P2.5 修订：不再用长按解锁）。
`UP 长按` 在普通页仍是锁屏。`OK 长按` 在普通页是返回上一级。

【实现】解锁目标由 `nav_set_unlock_target(&page_menu_page)` 在 `main.c` 注册，
nav 不 include 任何具体页面，依赖方向不变。
空闲 30 s 熄屏时自动锁屏（原"锁屏后固定 10 s 熄屏"作废）。

---

## 4. 页面状态机

```
                   OK 单击（前进）
   BOOT ──► MENU ──► SETTINGS ──► 日期时间 / 关于
                ├─► DIAG
                └─► LOCK（任意键解锁 ──► MENU）

                   OK 长按（返回）
   SETTINGS 子页 ──► SETTINGS ──► MENU（根页，OK 长按无动作）

                   UP 长按（锁屏，保持亮屏）
   任意页面 ───────────────────────────► LOCK
```

- 前进只发生在相邻层：`MENU→SETTINGS/DIAG`、`SETTINGS→子页`；锁屏→MENU 是"解锁"不是 push。
- 返回只退一层：`SETTINGS/DIAG→MENU`、`SETTINGS→子页→SETTINGS`；MENU 是根页，再返回无动作。
- `UP 长按` 是唯一的跨级操作：销毁当前页、清空栈、回 `LOCK`，保持亮屏；
  锁定 10 秒无操作后由 `svc_power` 熄屏，锁屏状态不变。
- 开机永远进入 `LOCK`；不恢复上次页面。

### 4.1 进入/退出条件汇总

| 转换 | 触发 | 条件 | 备注 |
| --- | --- | --- | --- |
| BOOT → LOCK | `nav_start(&page_lock)` | 显示与 LVGL 就绪 | 失败则停在启动日志 |
| LOCK → MENU | 任意键短按 | 无 | 解锁（清栈回根页） |
| MENU → LOCK | UP 长按 | 无 | 锁屏（不进栈） |
| MENU → SETTINGS/DIAG | OK 单击 | 无 | push |
| SETTINGS/DIAG → MENU | OK 长按 | 无 | pop |
| MENU → SETTINGS | OK 单击选中 SETTINGS | 栈深 < 4 | push |
| MENU → DIAG | OK 单击选中 DIAG | 栈深 < 4 | push |
| SETTINGS/DIAG → MENU | OK 长按 | 无 | pop |
| 任意页 → LOCK | UP 长按 | 非 LOCK | 清栈 + replace，保持亮屏 |

### 4.2 熄屏、锁屏与唤醒

| 事件 | 行为 |
| --- | --- |
| 空闲 `dim_s` | `svc_power` 进入 DIM（背光 20%），页面与锁屏状态不变 |
| DIM 后 `off_s` | 进入 OFF（背光 0），**不锁屏**，页面不变，LVGL 继续运行 |
| 任意页 `UP 长按` | 立即锁屏（进入 LOCK），**保持亮屏** |
| OFF 下第一次按键 | 只亮屏：恢复 ACTIVE，**整轮按压被吞掉**（不解锁、不操作页面） |
| OFF 下第二次按键 | 交回页面；因处于锁屏，**任意键短按即解锁进菜单** |
| DIM 下按键 | 亮屏并**照常执行**该键动作（暗屏不锁屏，无需二次确认） |
| 唤醒后 | 若因超时熄屏：停留原页面且未锁屏；若因 `UP 长按` 熄屏：停在 LOCK |

【决策】熄屏不改变导航状态、不自动解锁：非锁屏页超时只熄屏，锁屏页 10 秒后熄屏但仍锁定。
设备没有 MCU 可控的电源键，"黑屏后按一下就跳页面"是更糟的体验。锁屏入口有两个：开机、
`UP 长按`。

### 4.3 自动息屏设置

| 设置值 | 行为 |
| --- | --- |
| 15 / 30 / 60 / 120 s | 非锁屏页面闲置后：10 s 进入 DIM，到设定秒数进入 OFF |
| 永不 | 不 DIM、不 OFF；锁屏页仍在 10 s 后熄屏 |

【决策】"永不"只作用于非锁屏页面，锁屏的 10 秒熄屏始终生效，避免锁屏页长期点亮耗电。

---

## 5. 输入路径与并发

```
bsp_button 回调（esp_timer 任务）→ xQueueSend
        → app_input 任务
            → nav_handle_key（获取 LVGL 锁 200 ms）
                ├─ svc_power_notify_key() → 若处于 DIM/OFF，消费事件并返回
                ├─ current->on_key()
                └─ 释放锁
```

- 按键事件只有 `CLICK`、`LONG` 两种进入业务层（`PRESS/DOUBLE/RELEASE` 在 `app_input` 丢弃）。
- `nav_handle_key` 是唯一入口；页面不得直接读队列。
- 队列满时 `app_input` 丢弃并计数，`page_diag` 显示 `DROPPED`。
- 锁获取失败：丢弃本次事件并计数，不阻塞输入任务。

【待验证】一次按键（含页面重建）持锁时长；目标是 < 50 ms。若超时，
再评估把"重建"拆成两步（先建后换）——但 LVGL 建对象必须持锁，拆分的收益有限。

---

## 6. 失败与边界

| 场景 | 处理 |
| --- | --- |
| `on_create` 中 `lv_obj_create` 返回 `NULL` | 页面标记失败，`nav_push` 返回 `false`，保留当前页 |
| 栈满 | `nav_push` 返回 `false`，提示栏显示 `--` 1 s |
| `pop` 后父页重建失败 | 回退到栈内最近可创建页（根页 MENU），记录错误 |
| 页面 `on_key` 内再次调用 `nav_*` | 允许（同一任务、递归锁），但 `on_key` 必须立即返回 |
| 连续快速按键 | 队列 8 项吸收；超过则丢弃并计数 |
| 按键恰好跨过长按阈值 | 按 §3.2 的边界判定，不做补偿 |

---

## 7. 可测试性

把纯逻辑抽出来，不依赖 LVGL：

```c
/* nav_core.c —— 只管理描述符栈 */
bool nav_core_push(nav_stack_t *s, const page_t *p, uint8_t max_depth);
const page_t *nav_core_pop(nav_stack_t *s);
const page_t *nav_core_replace(nav_stack_t *s, const page_t *p);
```

主机测试用例：

- 空栈 pop → 返回 NULL，不越界
- push 到 4 层后再 push → false
- push/pop 序列后 current 正确
- replace 不改变深度

【决策】P2.2 加 `tests/host/test_nav_core.c`，用 `cc -std=c11 -Wall -Wextra -Werror`
直接编译，不引入 Unity 或 IDF 测试框架。

---

## 8. 验收

- [ ] 五个页面可互相到达，返回路径与 §4 表一致
- [ ] 栈深不超过 4；第 4 层 push 被拒绝且界面有提示
- [x] 连续 100 次 MENU↔SETTINGS 往返，`largest` 不持续下降（P2.6 已测）
- [ ] 长按不触发单击动作（MENU 内 OK 长按只返回，不移动选中）
- [ ] 息屏后按键既点亮又执行动作（不吞事件）
- [ ] 锁屏下 OK 单击无动作；OK 长按一次直达菜单（深度 2）

## 7.1 返回钩子（P2.5）

页面可用 `on_back` 接管 `OK 长按`：

```c
typedef struct ui_page {
    ...
    void (*on_back)(void);   // 定义时由页面收尾并 nav_pop()，nav 不再自动出栈
} ui_page_t;
```

用途是"取消编辑并恢复原值"——恢复必须发生在页面销毁之前。设置页用它（编辑态取消、
非编辑态返回上一级），校时页用它（编辑态放弃字段 / 浏览态返回）；其余页面留 NULL，
沿用 nav 的默认出栈。
锁屏页不参与（锁屏在 nav 里先被拦截）。

## 8. 电源联动（P2.4）

```
svc_power 状态机 ──1Hz──► nav 心跳
   ACTIVE --20s--> DIM --10s--> OFF
                            └─ 返回 SVC_POWER_EV_OFF → nav_lock()（熄屏即锁屏）
   任意按键 ──► svc_power_filter_input() 先于页面路由执行
                 · 熄屏：点亮 + 吞掉整轮（第一下只亮屏）
                 · 暗屏：点亮 + 放行（事件照常进页面）
                 · 唤醒后：恢复配置亮度
```

- 输入过滤在 `nav_handle_key()` 的第一步，早于锁屏判断与页面路由。
- `svc_power` 不知道 nav 的存在：熄屏只返回事件位，由 nav 决定是否上锁（单向依赖）。
- 空闲计时用单调时钟，校时不影响电源状态。
