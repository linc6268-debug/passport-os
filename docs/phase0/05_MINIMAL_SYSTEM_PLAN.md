# 05 第一版最小可运行系统实施方案（Rev.2）

> **修订说明（2026-12-11 Rev.2）**：按用户决策 D5–D17（见 `06_DECISION_LOG.md`）重写。
> Rev.1 的"独立电量任务/独立监控任务/FreeRTOS Trace Facility/80 KB 硬门槛/模块 200 行上限"
> 均已删除；删除原因与替代方案见 §11。
> 原始调研结论仍保留在 00–04，不回改。

---

## 1. 范围锁定

### 必须实现（P1 验收项）

| # | 能力 | 判定标准 |
| ---: | --- | --- |
| 1 | 正常启动 | 串口出现 `Passport OS P1` 横幅与 `就绪` 行；30 s 内无重启、无 assert、无 TWDT |
| 2 | 屏幕显示 | 黑底白字单页：状态栏 + 5 行状态列表 + 提示栏；圆角内无文字被裁切 |
| 3 | 三键单击与长按 | UP/DOWN 移动选中行；OK 单击累计计数；长按事件可区分并写日志 |
| 4 | 电量百分比与电压 | 状态栏显示 `xx%`，列表显示 `xx%  xxxxmV`；不可用显示 `--` |
| 5 | 串口日志 | 启动信息、初始化结果、按键事件、堆报告，全部带 TAG |
| 6 | 基础堆监控 | 每 10 s 输出 `free` / `largest`（当前值优先），重复操作后不持续下降 |

### 明确不做

音频初始化、Wi-Fi、BLE 初始化、Android App、页面栈、应用框架、桌面、锁屏、设置、
中文界面、动画、任何业务应用、OTA、分区调整。

【决策】BLE 只写 `docs/BLE_REFERENCE.md`，不引入代码与依赖。

---

## 2. 工程骨架（实际文件）

```
PassportOS/
├─ CMakeLists.txt              project(PassportOS) + IDF project.cmake
├─ sdkconfig.defaults          官方基线 + 3 项追加
├─ partitions.csv              官方三行表，原样
├─ dependencies.lock           官方锁定文件，原样
├─ LICENSE                     MIT，FoloToy 版权
├─ UPSTREAM.md                 上游 commit / 复制清单 / 修改政策
├─ .gitignore                  build, sdkconfig, managed_components, 备份
├─ components/
│   └─ bsp/                    官方 BSP 全部 20 个文件，逐字节一致
├─ main/
│   ├─ CMakeLists.txt
│   ├─ main.c                  初始化编排 + 维护任务 + 输入→UI 映射
│   ├─ app_input.c/.h          队列 + 任务 + 丢弃计数
│   ├─ app_ui.c/.h             唯一页面（三段式、5 行、选中反白）
│   ├─ app_power.c/.h          CW2017 封装（init/poll/soc/mv）
│   ├─ app_monitor.c/.h        heap_caps 采样与日志
│   └─ ui_theme.h              布局/颜色/字体常量唯一来源
├─ docs/
│   ├─ phase0/                 00–06
│   ├─ upstream/               官方提示文档副本
│   ├─ UI_DESIGN_SPEC.md
│   └─ BLE_REFERENCE.md
└─ tools/
    └─（P1 暂无；构建报告以文档形式产出）
```

【决策】不生成空模块。P1 只有上述 5 个 C 文件 + 5 个头文件；`app_*` 是在确有职责边界时
才拆分的，不是"每功能一模块"的机械套用。

---

## 3. 依赖与配置

### 3.1 依赖（与官方一致，不增不减）

【事实】`components/bsp/idf_component.yml`：

```yaml
dependencies:
  idf: ">=5.5.3,<5.6.0"
  lvgl/lvgl: "^9.5.0"
  espressif/esp_lvgl_port: "2.9.0"
  espressif/button: "4.2.0"
  espressif/esp_codec_dev: "1.6.2"
```

`dependencies.lock` 原样复制，锁定：IDF 5.5.3、LVGL 9.5.0、esp_lvgl_port 2.9.0、
button 4.2.0、esp_codec_dev 1.6.2、cmake_utilities 1.1.1。

### 3.2 `sdkconfig.defaults` 追加项（仅 3 条）

| 项 | 值 | 依据 |
| --- | --- | --- |
| `CONFIG_LV_FONT_MONTSERRAT_24` | `y` | UI 规范菜单行 24 px；官方只开 14/20 |
| `CONFIG_ESP_MAIN_TASK_STACK_SIZE` | `4096` | 官方未覆盖，默认 3584 对"BSP 初始化 + 建页"偏紧 |
| `CONFIG_LOG_DEFAULT_LEVEL_INFO` | `y` | 固定日志级别，避免不同 IDF 默认值造成差异 |

【决策】不启用 `CONFIG_FREERTOS_USE_TRACE_FACILITY`：堆监控只需 `heap_caps_*`，
任务栈统计留到确实需要时再加（会额外占用 RAM 与 Flash）。

### 3.3 分区表

【事实】与上游 `partitions.csv` **逐字节一致**（D24）：

| 分区 | 偏移 | 大小 | 说明 |
| --- | ---: | ---: | --- |
| `nvs` | `0x9000` | `0x6000` | 键值存储 |
| `phy_init` | `0xF000` | `0x1000` | PHY 数据 |
| `factory` | `0x10000` | `0x7F0000` | 唯一应用分区（约 7.94 MB） |

设备按"全新机器"使用，不沿用原厂/Muse 的 `cardid`、`imgstore`、`audio` 等分区，
也不依赖其中任何数据。

【事实】原厂 `cardid` 已随整片擦除清空（`0x356000` 起为 `0xFF`），单独备份在
`<LOCAL_BACKUP>/`（16 KB，SHA-256 `[redacted]`）。
按新机器使用，不需要该分区；将来若要恢复原厂身份，按备份目录内 `README.txt` 写回即可。

---

## 4. 初始化序列（与 `main/main.c` 一致）

```
 1  ESP_LOGI 横幅 + build 时间 + IDF 版本
 2  reset reason + wake cause
 3  bsp_i2c_init()            失败 → 记录，继续（电量降级）
 4  bsp_i2c_scan()            仅诊断
 5  bsp_display_init()        失败 → 记录引脚号后 return
 6  bsp_lvgl_init()           失败 → return
 7  bsp_display_backlight(100)
 8  app_ui_create()           内部加锁；建状态栏/5 行/提示栏/两条分割线
 9  refresh_status_rows()     先填占位值（--），避免空白等待
10  app_input_init(on_input)  建队列(8) + 任务(3072, prio 5)
11  bsp_button_init(app_input_bsp_callback, NULL)
12  app_input_set_ready(true) 仅在 10、11 都成功后调用
13  xTaskCreate(app_maint, 3072, prio 3)
14  ESP_LOGI 就绪汇总
```

【决策】顺序保证：UI（8）早于按键（11）与业务分发（12）。事件到达时若 `ready=false`，
`app_input` 任务直接丢弃，不触碰 UI。

【事实】`bsp_battery_init()` **不在** `app_main` 里调用，而在维护任务首次运行时
（延迟 2 s）执行，因为它可能阻塞至 5 s（官方 `cw_wait_soc_ready` 最多 50 × 100 ms）。

---

## 5. 模块接口（与源码逐字对应）

### 5.1 `app_input`

```c
typedef enum { APP_KEY_UP=0, APP_KEY_DOWN, APP_KEY_OK, APP_KEY_COUNT } app_key_t;
typedef enum { APP_EV_CLICK=0, APP_EV_LONG } app_ev_t;
typedef void (*app_input_handler_t)(app_key_t, app_ev_t, uint32_t seq, uint32_t dropped);

esp_err_t app_input_init(app_input_handler_t handler);
void      app_input_set_ready(bool ready);
uint32_t  app_input_dropped(void);
const char *app_input_key_name(app_key_t);
const char *app_input_ev_name(app_ev_t);
void      app_input_bsp_callback(bsp_btn_t, bsp_btn_ev_t, void *user);
```

【事实】`_Static_assert` 校验 `BSP_BTN_UP/DOWN/OK` 与 `APP_KEY_*` 顺序一致。
【决策】队列满时 `++s_dropped`，绝不阻塞按键回调；`DROPPED` 行实时显示。

### 5.2 `app_ui`

```c
void app_ui_create(void);
void app_ui_move_selection(int delta);
void app_ui_set_status_battery(const char *text);
void app_ui_set_row_value(ui_row_id_t row, const char *text);
int  app_ui_selection(void);
```

【决策】所有函数内部 `bsp_lvgl_lock(200)`；拿不到锁就放弃本次更新（UI 非关键路径）。

### 5.3 `app_power` / `app_monitor`

```c
esp_err_t app_power_init(void);
void      app_power_poll(void);
int       app_power_soc(void);
int       app_power_mv(void);

void app_monitor_sample(app_memory_t *out);
bool app_monitor_is_low(const app_memory_t *mem);
void app_monitor_log(const app_memory_t *mem);
```

【决策】`app_power_poll()` 只在读数变化时打日志，避免 10 s 一条噪声。

---

## 6. 任务、队列与参数依据

| 项 | 值 | 设计依据 |
| --- | ---: | --- |
| `app_input` 任务栈 | 3072 B | 最深链 `lv_label_set_text_fmt`（vsnprintf ≈1 KB）+ LVGL 锁；留 ~50% |
| `app_input` 优先级 | 5 | 高于维护任务，按键响应优先 |
| 输入队列 | 8 项 | 三键 100 ms 内最坏 6 条（连点 + 长按终止）；8 可吸收一次 UI 卡顿 |
| `app_maint` 栈 | 3072 B | `bsp_battery_*`（I2C 事务约 200 B）+ snprintf + UI 调用 |
| `app_maint` 优先级 | 3 | 低于按键，避免电量轮询抢占 |
| 首次电量延迟 | 2000 ms | 让首帧先显示；`bsp_battery_init` 最长 5 s |
| 轮询周期 | 10000 ms | 电量变化是分钟级；堆采样同周期，可发现缓慢泄漏 |
| LVGL 缓冲 | 19200 B（BSP 固定） | 240×40×2，单缓冲，不属本阶段可调项 |
| 日志级别 | INFO | Debug 会显著拖慢启动与刷屏 |

【决策】只保留 2 个业务任务（input + maint）+ LVGL 任务 + 系统 `esp_timer` 任务。
不为电量、监控各建任务。

---

## 7. 内存预算与观测

### 7.1 预算（初值，构建后回填实测）

| 项 | 预算 | 说明 |
| --- | ---: | --- |
| LVGL 绘制缓冲 | 19200 B | BSP 常量，不可调 |
| 本工程任务栈 | 6144 B | input 3072 + maint 3072 |
| 队列 | ≈64 B | 8 × 8 B |
| 静态变量 | < 512 B | 各模块句柄/计数 |
| LVGL 对象 | 待实测 | 首屏约 20 个对象 + 字体缓存 |

### 7.2 观测方法

【决策】用 ESP-IDF `heap_caps_get_free_size` / `heap_caps_get_largest_free_block` /
`heap_caps_get_minimum_free_size`（`MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT`），
每 10 s 打印：

```
[MEM] free=118.4KB largest=98.0KB min=115.2KB
```

【决策】80 KB largest 是**优化目标**，写入验收报告但不作为通过/失败门槛。
泄漏判据：连续 200 次按键 + 10 次页面重绘（P1 只有一页，用重复按键代替）后，
`free` 与 `largest` 不出现单调下降。

【决策】低于 32 KB largest 时：日志加 `LOW`，列表 `HEAP` 行前缀 `! `。仅提示，不自动暂停。

---

## 8. 构建与验收

### 8.1 构建

```bash
cd <IDF_PATH> && . ./export.sh      # Windows Git Bash
cd <PROJECT>
idf.py set-target esp32c3
idf.py build
idf.py size
```

产物：`build/PassportOS.bin`、`build/PassportOS.elf`、`build/PassportOS.map`
（P1 不生成合并镜像；合并镜像只在烧录方案确认后生成）。

### 8.2 验收清单

- [ ] `idf.py --version` = v5.5.3
- [ ] 官方基线在未修改状态下可编译（先行验证，见 07 构建报告）
- [ ] 本工程 `idf.py build` 无 error；warning 逐条解释
- [ ] `idf.py size` 记录 DRAM / IRAM / Flash 三项
- [ ] 上板（**待授权**）：横幅、就绪行、无重启
- [ ] 上板：黑底白字、四角无文字裁切、选中行反白
- [ ] 上板：UP/DOWN 移动、OK 计数递增、长按可区分
- [ ] 上板：电量 `xx% / xxxxmV`，拔掉电量计时 `--`
- [ ] 上板：10 s 一条 `[MEM]`
- [ ] 60 s 内无 TWDT / assert / 堆持续下降

### 8.3 本阶段未验证项（预期）

- 实际帧率与屏幕观感（需上板）
- 三键实测电压与 `BSP_BTN_MV_TABLE` 的偏差（需上板）
- 电量精度（需充放电对比，且受 CW2017 profile 限制）
- LVGL 任务实际栈/优先级（读 `esp_lvgl_port` Kconfig 与运行时统计）

---

## 9. 交付物

| 文件 | 内容 |
| --- | --- |
| `docs/P1_BUILD_REPORT.md` | 工具链、官方基线构建、本工程构建、尺寸、依赖清单、SHA-256 |
| `docs/P1_CODE_GUIDE.md` | 启动调用关系图、每个新文件的阅读顺序、关键决策 |
| `build/PassportOS.bin` | 固件（未烧录） |
| `build/PassportOS.map` / `.elf` | 调试符号 |

---

## 10. 不变量（P1 期间不得破坏）

1. `components/bsp/**` 逐字节等于上游 `c1edee1`。
2. `main` 代码不出现 `gpio_*` / `i2c_*` / `i2s_*` / `esp_lcd_*` / `ledc_*` 直接调用。
3. 非 LVGL 任务访问 `lv_*` 必须经 `app_ui_*`（内部加锁）。
4. 按键回调只入队。
5. 页面代码不出现布局/颜色字面量（全部走 `ui_theme.h`）。
6. 不调用 `bsp_*_prepare_deep_sleep()`。
7. 不修改分区表、不写 eFuse、不擦 Flash。

---

## 11. 与 Rev.1 的差异（删除项及原因）

| Rev.1 内容 | Rev.2 处理 | 原因 |
| --- | --- | --- |
| `CONFIG_FREERTOS_USE_TRACE_FACILITY=y` | 删除 | D6：堆监控用 IDF 现有接口即可，不为统计付 RAM/Flash |
| 电量任务 2560 B、独立监控任务 2048 B | 合并为 `app_maint` 3072 B | D7：低频功能共用一个维护任务 |
| "80 KB largest 作为验收门槛" | 改为优化目标 | D11：无实测依据前不做硬门槛 |
| 低内存"降级模式 / 暂停定时器" | 改为日志 + 屏幕提示 | D12：避免引入未验证的自动机制 |
| "每模块 ≤ 200 行" | 删除 | D13：以可理解性衡量，不以行数 |
| 泄漏判据含 min_free | 改为以当前 free/largest 为主 | D14 |
| 计划中的 `app_ui_home` / 无 `ui_theme.h` | 改名 `app_ui`，新增 `ui_theme.h` | D18：集中管理主题常量 |
| 未定义可视风格 | 引用 `docs/UI_DESIGN_SPEC.md` | D18–D21 |
| 计划 3 个功能任务各自建堆 | 2 个业务任务 | D7 |
| 未包含 BLE 储备 | 新增 `docs/BLE_REFERENCE.md` | D22 |
