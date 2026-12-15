# P2 分阶段实施计划

> 原则：每个子阶段独立可构建、可上板、可回退；一次只做一个子阶段；稳定后单独提交。
> 状态：**P2.1 已实施（2026-12-12，见 `P2.1_REPORT.md`）**；P2.2 起仍为计划。

---

## 1. 阶段总览

| 阶段 | 主题 | 新增/改动文件 | 独立验收 | 提交 |
| --- | --- | --- | --- | --- |
| P2.1 | 公共 UI 组件 | `ui_theme.h`、`ui_kit.*`、`ui_list_math.*`、`page_diag.*` | 诊断页用新组件重建，外观/按键与 P1 等价 | `p2.1: ui kit` |
| P2.2 | 页面导航 | `ui_page.h`、`nav.*`、`nav_core.*`、`page_menu.*` | 菜单 ↔ 诊断可往返，栈深受限 | `p2.2: navigation` |
| P2.3 | 时间与配置 | `svc_time.*`、`svc_config.*` | 未校时显示 `--`，写入后走时、重启保持 | `p2.3: time and config` |
| P2.4 | 桌面与锁屏 | `svc_power.*`、`page_lock.*`、`page_home.*`、`ui_font_clock_64.c` | 开机锁屏 → 桌面 → 菜单；闲置暗屏/熄屏 | `p2.4: lock and home` |
| P2.5 | 系统设置 | `page_settings.*` | 亮度/超时/时间/时区可改并持久化 | `p2.5: settings` |
| P2.6 | 资源与功耗验证 | 仅文档与少量调参 | 电流、内存、长时运行报告 | `p2.6: measurements` |

依赖关系：P2.1 → P2.2 → P2.3 → P2.4 → P2.5 → P2.6。P2.3 可与 P2.2 并行设计，但代码必须
按序合并，避免 `nav` 与 `svc_time` 同时改 `main.c` 造成冲突。

---

## 2. P2.1 公共 UI 组件（详细方案）

### 2.1 范围

- 扩 `ui_theme.h`：新增列表/状态栏/提示栏常量，字体指向统一宏。
- 新增 `ui_kit.c/.h`：`ui_frame_*`、`ui_list_*`、`ui_kit_divider/label`。
- 新增 `ui_list_math.c/.h`：`ui_list_clamp_index`、`ui_list_page_top`（纯逻辑）。
- 把 P1 的 `app_ui.c/.h` 改造为 `page_diag.c/.h`：
  - 数据不变：BATTERY / HEAP / LAST KEY / OK COUNT / DROPPED；
  - 结构改为 `ui_frame` + `ui_list`；
  - 去掉 `app_ui_*` 的逐函数加锁，改由 `main.c` 在调用点持锁（与 P2.2 的临界区模型一致）。
- `main.c`：仍直接驱动诊断页（`page_diag_create()`），暂不引入 nav。

### 2.2 接口冻结（P2.1 结束后不再改）

```c
void      ui_frame_create(ui_frame_t *f, const char *title);
void      ui_frame_destroy(ui_frame_t *f);
void      ui_frame_set_status(ui_frame_t *f, const char *left, const char *right);
void      ui_frame_set_hint(ui_frame_t *f, const char *left, const char *right);
void      ui_frame_load(ui_frame_t *f);

void      ui_list_create(ui_list_t *l, lv_obj_t *parent,
                         const ui_list_item_t *items, uint16_t count);
void      ui_list_move(ui_list_t *l, int delta);
void      ui_list_set_selected(ui_list_t *l, int index);
int       ui_list_selected(const ui_list_t *l);
void      ui_list_refresh(ui_list_t *l);
void      ui_list_set_value(ui_list_t *l, uint16_t index, const char *value);

lv_obj_t *ui_kit_divider(lv_obj_t *parent, int y);
lv_obj_t *ui_kit_label(lv_obj_t *parent, const char *text,
                       const lv_font_t *font, uint32_t color);
```

### 2.3 实施步骤

1. 写 `ui_list_math.c` + 主机测试，先证明边界正确（count=0/1/5/6/12）。
2. 写 `ui_kit.c`：先 frame，再 divider/label，最后 list。
3. 用 frame + list 重写诊断页，保持原有 5 行数据与按键行为。
4. `main.c` 改为：`bsp_*` 初始化 → `page_diag_create()` → 输入就绪。
5. 编译、上板、截图对比；记录对象数与 `largest` 变化。

### 2.4 验收（P2.1 已执行，结果见 `P2.1_REPORT.md`）

- [x] `idf.py build` 0 warning
- [x] 列表边界用例全过（目标机启动自检，11 组）
- [x] 诊断页 5 行内容与 P1 一致（代码等价）
- [ ] 状态栏/提示栏/行高观感与四角裁切 —— **NOT RUN**（需目视）
- [ ] UP/DOWN 移动选中、到边界停住 —— **NOT RUN**（需按键）
- [x] `largest` 下降 ≤ 6 KB（实测 0 KB）
- [~] 单页对象 ≤ 31 —— **实测 34**，原估计漏算容器对象，按实测记录

### 2.5 明确不做

- 不做 nav、不做锁屏/桌面、不做时间、不做设置。
- 不做列表滚动动画、不做图标、不做多主题。

---

## 3. P2.2 页面导航

### 范围

- `ui_page.h`：页面契约（`on_create/on_destroy/on_key/on_tick`）。
- `nav.c/.h`：栈、1 Hz `lv_timer`、`nav_handle_key`、`nav_push/pop/replace`。
- `nav_core.c/.h`：纯描述符栈，供主机测试。
- `page_menu.c/.h`：两项（DIAGNOSTICS、SETTINGS 占位），用于验证跳转。
- `main.c`：输入回调从 `page_diag_key` 改为 `nav_handle_key`；根页暂为 MENU。

### 关键实现点

- `nav_handle_key` 入口取锁 200 ms，整条链路持锁；页面 `on_key` 不再加锁。
- `on_tick` 由唯一的 `lv_timer(1000 ms)` 调用；页面不得自建 1 Hz 定时器。
- 切换严格按 `destroy → create → load`，先销毁后创建。
- 栈深 4；`push` 失败返回 false。

### 验收（P2.2 已执行，结果见 `P2.2_REPORT.md`）

- [x] MENU ↔ DIAG 往返 100 次，`largest` 不下降（112.0 → 112.0 KB）
- [~] 第 4 层 push 被拒绝 —— 代码已实现，只上板验到 2 层；深度上限由 `nav_core` 自检覆盖
- [x] OK 长按只返回，不移动选中
- [ ] UP 长按清栈锁屏 —— **P2.4 实现**（当前路由给页面，菜单忽略）
- [x] 纯栈逻辑自检：空栈 pop、深度上限、replace 深度不变（启动 PASS）
- [x] 页面销毁后无残留指针（重复进入均为 34 对象，100 轮无下降）

---

## 4. P2.3 时间与配置

### 范围（P2.3 实际实现，与原计划的偏差）

- `svc_config.*`：NVS namespace `pos`，**3 个键**（epoch / time_valid / tz_min）+ 版本键。
  原计划 7 个键里，亮度、自动息屏、24 小时制等在 P2.5 做设置页之前没有消费者，故未落地。
- `svc_time.*`：**改用标准库时基**（`settimeofday` / `time` / `localtime_r` / `strftime` /
  `tzset`），不再自建 `base_epoch + mono`。理由见 `00_P2_ARCHITECTURE.md` §7。
- `page_menu`：状态栏**中段**显示 `HH:MM`（原计划是列表里加一行，会破坏列表语义）。

### 关键实现点

- 启动顺序：`svc_config_init()` → `svc_time_selftest()` → I2C → Display → LVGL →
  `svc_time_init()` → `nav_start()`。
- NVS 失败（含需要格式化）**不擦除**：降级为内存配置，`set` 返回 `ESP_ERR_INVALID_STATE`。
- 落盘：校时后立即写；运行期每小时由现有维护任务检查（不新增任务、不新增定时器）。
- 校时入口唯一：`svc_time_set_epoch()`。未来 BLE / 手动 / NTP 都走这里。

### 验收（P2.3 执行情况，2026-12-12 04:20 无人值守）

- [x] 编译 0 warning（含正式版复编）
- [x] `svc_time_selftest()` 9 组用例全 PASS（时区、分/时/日/年进位、闰日、UTC 对照）
- [x] 校时后正常走时（10.002 s 走 10 s；`hm=04:01 date=2026-12-12 wd=SAT`）
- [x] 配置默认值（空 NVS 首启 `epoch=0 valid=0 tz=480`）
- [x] 配置持久化（各次重启都从 NVS 读到非 0 epoch）
- [x] 软重启时间连续（不回拨，见 `P2.3_REPORT.md` §1.3）
- [~] 空 NVS 显示 `--:--` —— 分支与文案已验证，**屏幕观感未目视**
- [~] 重复操作后 Heap —— 空闲采样稳定（`240.8 KB / 112.0 KB` 不变），**无按键操作样本**
- [x] 冷启动走 NVS 恢复分支 —— **PASS（故障注入模拟，非真实拔电）**
- [ ] 真实断电冷启动 —— **NOT RUN**（串口/刷机 reset 都不清 RTC 域）
- [ ] 非法配置夹紧 / 版本不符重置 —— **NOT RUN**（无主机侧写 NVS 的工具）

---

## 5. P2.4 桌面与锁屏

### 范围

- `ui_font_clock_64.c`：`lv_font_conv` 生成数字子集（`0-9 : -`）。
- `page_lock.*`：标题、`OK: UNLOCK` 提示，无其他元素。
- `page_home.*`：64 px 时钟、20 px 日期+星期、状态栏电量。
- `svc_power.*`：`ACTIVE/DIM/OFF` 状态机、背光档位、闲置计数、按键唤醒。
- `nav` 根页改为 LOCK；HOME OK → MENU。

### 关键实现点（P2.4 实际落地）

- 时钟字体只被 `ui_clock` 引用，其它页不链入（本次三个字库都被链接，因桌面/列表都用）。
- 时间未设置时显示 `--:--` / `----年--月--日` / `---`，不显示 1970。
- 闲置计数由 1 Hz 心跳驱动；任意按键重置并唤醒。
- DIM/OFF 下第一次按下只唤醒，并吞掉该键整轮后续事件。
- 背光只经 `svc_power`；页面不直接调 BSP。
- 锁屏不进导航栈（`nav_lock` 只换显示页），解锁清栈回桌面。
- 状态栏时间/电量由 `ui_kit_refresh_status()` 统一刷新，页面不再各自查询。

### 验收（P2.4 执行情况，2026-12-12）

- [x] 开机进桌面；OK 进菜单；OK 长按逐级返回（内部测试驱动验证链路）
- [x] 任意页 UP 长按立即锁屏（代码已接全局；栈保持不变）
- [x] 熄屏后按键只唤醒、不执行页面动作（`唤醒后 页面=lock 仍锁屏=1`）
- [x] 解锁回桌面且栈深 1；2×100 轮锁/解锁最大栈深恒为 1
- [x] 空闲 20 s 暗屏、30 s 熄屏并自动锁屏（日志实测 20.4 s / 30.4 s）
- [x] 时钟按秒刷新且只改文本（对象数不增长，进入页面 11~12 个对象）
- [x] 菜单选中项返回后恢复（0 → 1）
- [x] 中文字库覆盖检查 PASS（80 码位）
- [ ] 64 px 数字宽度与四角裁切 —— **NOT RUN**（需目视；静态计算约 154 px / 208 px 可用）
- [ ] 三键真实手感与唤醒时序 —— **NOT RUN**（模拟按键不覆盖物理层）

---

## 6. P2.5 系统设置

### 实际范围（与原计划的偏差）

原计划五项是「亮度 / 自动息屏 / 设置时间 / 24 小时制 / 时区 / 关于」，落地时去掉了 **24 小时制**
（当前只有一种显示方式，加上去等于多一个没有消费者的配置项），其余四项 + 关于保留：

| 项 | 实现 | 与原计划的差异 |
| --- | --- | --- |
| 亮度 | 10–100，步长 10，实时预览 | 原计划 0–100，改为 10 起（防"黑屏看不出死机"） |
| 自动熄屏 | 15/30/60/120/300/永不 | 原计划只有暗屏+熄屏两个独立时长；合并为一个，暗屏按 2/3 推导 |
| 日期时间 | 年/月/日/时/分 五字段 | 一致 |
| 时区 | −12:00…+14:00，步长 30 分钟 | 原计划步进 15 分钟，改为 30（覆盖所有常见时区） |
| 关于 | 版本/构建/固件/芯片/IDF/LVGL/Flash | 原计划含"构建时间"，改为**git 短哈希**（构建时间每次编译都变，参考价值低） |

### 关键实现点

- 单值编辑抽成 `ui_edit`（亮度与时区共用）：步进、夹紧、格式化、预览、确认；
  多字段的校时页不复用它（语义不同：确认是"下一字段"而不是"提交"）。
- 编辑的三段式：**预览不落盘 → 确认才写 → 取消/页面销毁恢复**。
- `ui_page_t` 新增 `on_back` 钩子：编辑页借此接管 `OK 长按`，先恢复原值再 `nav_pop()`。
- 暗屏时刻 = `auto_off × 2/3`，单一公式保证"暗屏永不晚于熄屏"。
- 校时用 `mktime()` 把本地字段换算成 UTC，不自己算时区偏移。
- 关于页全部用运行时/编译期接口取值，只有"系统版本"是源码常量。
- 字库 ASCII 扩到可见全集（32–126），消掉拉丁字符缺字静默空白的风险。

### 验收（2026-12-12 17:40 端到端自测）

- [x] 设置页进入 / 返回；子页 4 层栈不越界
- [x] 亮度预览不落盘、取消恢复、确认保存
- [x] 自动熄屏改「永不」后 `tick` 不再自动迁移；改回 30 秒后暗屏 20 秒
- [x] 手动校时保存成功；闰年与月份天数正确；非法字段被拒绝且不改系统时间
- [x] 时区改动只改显示，UTC 时间戳不变；取消后恢复
- [x] 配置跨重启保持；改回默认值后重启读到 80% / UTC+8 / 30 秒
- [x] 20 轮进出设置页 `free 238K→238K`、`largest 112K→112K`
- [x] 中文字库覆盖检查 PASS（188 码位）
- [ ] 三键手感、屏幕观感、熄屏打断编辑的瞬间画面 —— **NOT RUN**（需人工）
- [ ] "值未变不写 Flash" 的写入次数 —— **NOT RUN**（无观测工具；逻辑上同值直接 return）

---

## 7. P2.6 资源与功耗验证

### 范围

只测量、只调参、只写文档；**不加功能**。

### 测量项

| 项 | 方法 | 记录 |
| --- | --- | --- |
| 启动时间 | 串口时间戳 | 冷启动到 LOCK / HOME |
| 各页对象数 | 代码内计数或人工清点 | frame/list/home |
| 运行时堆 | `[MEM]` 日志 | 每页进入后 free/largest |
| 反复切换 | 100 次 HOME↔MENU↔SETTINGS | 前后差值 |
| 长时运行 | 1 h 空闲 + 每 5 min 一次按键 | 是否单调下降 |
| 电流 | 外部 USB 功率计或电流表 | ACTIVE/DIM/OFF 三态 |
| 帧率 | 目视 + 可选翻转 GPIO | 时钟刷新是否流畅 |

【事实】P2 没有 deep sleep，所以"功耗"只到 OFF（背光 0、LVGL 仍跑）。
若 OFF 电流仍偏高，记录为 P3 的输入，不在 P2 里临时加睡眠逻辑。

### 验收

- [ ] 报告写入 `docs/P2_REPORT.md`（实测值 + 未验证项）
- [ ] `largest` 稳态 ≥ 90 KB（低于 60 KB 触发告警）
- [ ] 1 h 无重启、无 assert、无持续下降
- [ ] 电流三态数据可复现（同一天、同一线缆）

---

## 8. 测试与提交纪律

### 每个子阶段

1. `idf.py build`：0 error、0 warning。
2. 纯逻辑自检：本机没有主机 C 编译器（只有 riscv32 交叉工具链），
   因此把"主机单测"改为**目标机启动自检**（`ui_list_math_selftest()`），
   每次开机跑一次并打印 PASS/FAIL。新增纯逻辑模块时沿用这一做法。
3. 上板：按该阶段验收清单逐项勾选；未做的写 NOT RUN。
4. 记录 `[MEM]` 前后值。
5. 稳定后提交，信息格式 `p2.N: <一句话>`。

### 禁止

- 一次提交跨两个子阶段。
- 未上板就声称"通过"。
- 为了让编译过而改 `sdkconfig` 默认值（除非有记录）。
- 引入新依赖（P2 全程不加 `idf_component.yml` 条目）。

---

## 9. 风险与预案

| # | 风险 | 触发 | 预案 |
| ---: | --- | --- | --- |
| 1 | 64 px 时钟字体生成失败 | `lv_font_conv` 不可用 | 退回 48 px 并记录偏差，不改整体风格 |
| 2 | 页面重建持锁过久 | 单次 > 50 ms | 简化页面对象；必要时把列表行数降到 5 固定 |
| 3 | `largest` 被 LVGL 对象吃掉 | < 60 KB | 减少每页对象；复用同一批行对象而非重建 |
| 4 | NVS 写入磨损 | 频繁改设置 | 只写变化项；时间 6 h 一次 |
| 5 | 三键设置时间体验差 | 逐字段编辑繁琐 | P2.5 先接受；P5 由手机校时替代 |
| 6 | 时区/夏令时错误 | 用户非常住时区 | 明确只支持固定偏移 |
| 7 | 熄屏电流偏高 | P2.6 实测 | 记录给 P3；不在 P2 加睡眠 |

---

## 10. 边界确认

P2.1 已执行的部分（与原文"本轮不做"的差异，原文保留以便追溯）：

- 修改了 `main/*.c` 与 `ui_theme.h`（P2.1 的定义就是重构它们）。
- `app_ui.c/.h` 被 `page_diag.c/.h` 取代并删除。
- 未新增组件、未改 `dependencies.lock`、未新增第三方依赖。
- 已烧录设备（app-flash，布局未变）。

P2.1 之后仍未做：

- 未引入 nav、锁屏、桌面、时间服务、设置页。
- 未改 `partitions.csv`、未做完整烧录、未碰 bootloader。

---

## 8. P2.6 执行结果（2026-12-12 晚）

原计划见 §7；实际执行情况：

| 计划项 | 实际 | 备注 |
| --- | --- | --- |
| 100 次 HOME↔MENU↔SETTINGS 切换 | **100 轮**（`run_tests` 页面往返） | free/largest 零漂移 |
| 100 次锁屏/解锁 | **100 轮** | 同上 |
| 长时运行 1 h | **20 分钟**（`soak.csv`，30 s 采样） | 1 h **NOT RUN** |
| 电流三态 | **NOT RUN** | 无电流表，分析见 `docs/P3_POWER_PREP.md` |
| 启动时间 / 对象数 / 稳态堆 | 已测（见 `P2.6_REPORT.md` §7） | 调试版与正式版分别记录 |
| 帧率 | 目视 **NOT RUN** | 时钟秒变更无卡顿现象（未量化） |

额外完成（原计划没有的）：

- 低内存真机截帧（`dbg_capture` + `tools/capture_screen.py`），11 张界面截图；
- 串口命令通道与 15 项自动化回归（`tools/run_tests.py`）；
- 时区步长 30 → 15 分钟；配置写入计数；`PROJECT_VER` 与 git 哈希分离。

---

## 9. v0.1.1 结构调整（2026-12-12 21:30）

用户反馈"从菜单 `OK 长按` 返回后看起来像锁屏，而且不是真的锁屏"。实测导航正确
（`page=home locked=0`），问题在于桌面与锁屏共用时钟块、无法一眼区分。

最终方案：**取消桌面层**（第一版"给桌面加标题"已作废）。

| 项 | 结果 |
| --- | --- |
| 根页 | 菜单（开机直达） |
| 菜单 `OK 长按` | 无动作（根页） |
| 锁屏解锁 | 直接回菜单（深度 1） |
| 删除 | `page_home.c/.h`、`nav_set_unlock_target()` |
| 栈深 | `MENU→SETTINGS→子页` 3 层（上限 4） |
| 镜像 | 719,552 B（比含桌面版 −432 B） |
| 回归 | `tools/run_tests.py` 15 项全 PASS（含 30 轮 ×2） |

---

## 10. v0.1.2 布局优化（2026-12-12 21:50）

| 项 | 结果 |
| --- | --- |
| 行高 | 44 → 38 px（24 px 行高上下各 7） |
| 可见行数 | 5 → 6（校时页 6 行一屏全显，含「保存」） |
| 列表位置 | 顶部留白 4 → 7，底部余 6 px，近似垂直居中 |
| 锁屏时钟 | 整块下移 10 px，大时钟中心落在内容区中心 |
| 验证 | 编译期溢出检查 + 像素扫描（无悬空线）+ 15 项回归 PASS |

---

## 11. v0.1.3 列表逐行滚动（2026-12-12 22:05）

| 项 | 结果 |
| --- | --- |
| 滚动方式 | 按页对齐（`sel % visible`）→ **逐行**（top 只 ±1） |
| 末项 | 贴底（`top = count - visible`），尾部不空行 |
| 接口 | `ui_list_page_top` → `ui_list_scroll_top`（语义更名） |
| 验证 | 启动自检 + 16 项回归（新增 `列表逐行滚动不跳页`） |
