# 01 上游工程结构、构建体系与依赖分析

> 上游基线：FoloToy `ai-passport` @ `c1edee11d69904eb9ff5040f368ad4980f40eeb5`（2026-11-26，共 302 commits）
> 本地检出：`<SDK_ROOT>/folotoy-ai-passport`（只读参考）
> 标记：【事实】源码/配置确认；【建议】本项目选择；【待验证】需实机或上游确认。

---

## 1. 仓库与远端差异

### 1.1 双远端现状

【事实】2026-12-11 实测 `git ls-remote`：

| 远端 | `main` HEAD | 关系 |
| --- | --- | --- |
| `github.com/FoloToy/ai-passport` | `c1edee11d69904eb9ff5040f368ad4980f40eeb5` | 领先 |
| `gitee.com/FoloToy/ai-passport` | `1c9e8b12c9c11a48419ea6c322c8a5d386d8ff22` | 落后 26 个提交，无独有提交 |

`git rev-list --count gitee/main..origin/main = 26`，反向为 0。Gitee 是**纯镜像**，
不存在"两边各有独家修改"的分叉。

### 1.2 Gitee 缺失的实质改动

【事实】用 `git merge-base --is-ancestor` 逐个核对：

| commit | 内容 | Gitee 是否包含 |
| --- | --- | --- |
| `7c95f91` | `fix(bsp): lock the decoded key so a held key cannot report its neighbour` | 否 |
| `716080d` | `feat(bsp): expose a supported screen-frame capture hook from bsp_display` | 否 |
| `210c727` | 截帧回调不得阻塞渲染任务的文档说明 | 否 |
| `7798c40` | `fix(bsp): keep CW2017 usable after cold-start wait timeout (soft degrade)` | 是 |

前两项直接影响本项目：

- `7c95f91` 是**按键锁**（`bsp_button.c` 的 `decoder_feed`）。缺失它的版本在三键长按时
  会把断触误判成相邻按键，直接破坏"实体按键交互统一"这一核心体验。
- `716080d` 提供 `bsp_display_capture`，是未来做截图/调试/串流 UI 的唯一官方支持路径。

【建议】基线锁定 **GitHub `main` @ `c1edee1`**。Gitee 仅作为网络不可达时的源码获取备份，
且必须另行核对是否已同步到 `c1edee1`。

【待验证】上游是否会对 Gitee 做周期性回同步（`sync-main.yml` 只出现在 GitHub workflows 中，
未观察到反向同步）。这决定长期维护时应跟踪哪一端。

---

## 2. 工程结构

【事实】仓库根目录（418 个受版本控制文件）：

```
CMakeLists.txt              project(FoloToy-AI-Passport)，仅 include IDF project.cmake
sdkconfig.defaults          目标/Flash/LVGL/BLE/FreeRTOS 基线配置
partitions.csv              三行最简分区表
dependencies.lock           Managed Components 解析结果（含 IDF 版本）
AGENTS.md / AGENTS.zh_CN.md AI 工作规范（薄路由）
components/bsp/             板级支持包（唯一 L3 资产）
main/                       硬件测试基线 demo（7 个测试页 + 导航 + 像素 UI）
docs/                       产品、硬件、开发、贡献、参考档案
skills/                     5 个必需技能 + 3 个发布后技能
tests/                      主机侧桩测试（约 20 个 C/Python 用例 + 5 组桩头文件）
tools/                      validate.sh、check_repo.py、check_glyphs.py、镜像归档/校验
.github/workflows/          build-firmware / firmware-checks / static-checks / sync-main
```

代码规模（`wc -l` 实测）：`components/bsp/src` 9 个 C 文件共 1765 行，`main` 12 个 C 文件
共 1800 行，合计约 3.6k 行。**这是一个可被一个人完整读懂的体量**，也是选择它作为基线的
重要理由。

### 2.1 `components/bsp` 清单

【事实】

| 文件 | 行数 | 职责 |
| --- | ---: | --- |
| `include/bsp_pins.h` | 103 | 引脚/总线/时序常量单一事实来源 |
| `include/bsp_i2c.h` | 23 | 共享 I2C 总线 |
| `include/bsp_display.h` | 49 | LCD + 背光 + LVGL 接入 + 锁 |
| `include/bsp_display_capture.h` | 51 | 刷屏区域截帧钩子（纯 C，可主机测试） |
| `include/bsp_button.h` | 59 | 三键 ADC 事件 |
| `include/bsp_audio.h` | 47 | ES8311 播放/录音/休眠 |
| `include/bsp_battery.h` | 21 | CW2017 SOC/电压 |
| `src/bsp_display.c` | 288 | SPI2 + ST7789P3 厂商序列 + LEDC 背光 |
| `src/bsp_display_lvgl.c` | 141 | `esp_lvgl_port` 注册 + 圆角遮罩 + 截帧投递 |
| `src/bsp_display_rounding.c` | 65 | 圆角行跨度计算（纯逻辑） |
| `src/bsp_button.c` | 321 | ADC oneshot + 校准 + 按键锁 + `iot_button` 三驱动 |
| `src/bsp_audio.c` | 570 | ES8311 codec + I2S 全双工 + suspend 序列 |
| `src/bsp_es8311_sleep_check.c` | 17 | 休眠寄存器校验表 |
| `src/bsp_battery.c` | 248 | CW2017 profile 写入/校验/软降级 |
| `src/bsp_i2c.c` | 81 | 总线创建 + 扫描 + 深睡高阻 |
| `src/bsp_display_capture.c` | 34 | 截帧状态机 |

【建议】Passport OS 对 `components/bsp` 的策略是**整体保留、只读、按头文件调用**。
不复制进自己的目录，不 fork 修改；确需扩展时新增 `bsp_<feature>.h/.c` 并单独记录补丁。

### 2.2 `main` 清单（官方基线 demo）

【事实】`main/main.c` 注册 7 个测试页（`DEMOS[]`，`main.c:27-42`）：

| 索引 | 名称 | 源文件 | 页面职责 |
| ---: | --- | --- | --- |
| 0 | Display | `demo_display.c` | 纯色块 + 背光 100/50/10% |
| 1 | Button | `demo_button.c` | 事件流日志 + 100 ms 实时 ADC mV |
| 2 | Audio | `demo_audio.c` | 1 kHz 方波播放 / 录 3 s 回放 |
| 3 | Battery | `demo_battery.c` | SOC + mV，1 s 刷新 |
| 4 | Wi-Fi | `demo_wifi.c` | STA 扫描 SSID/RSSI |
| 5 | BLE | `demo_ble.c` | NimBLE 不可连接广播 |
| 6 | Low Power | `demo_low_power.c` | 2 s light sleep / 5 s deep sleep |

另有 `demo_navigation.c`（菜单状态机，纯逻辑）、`ui_pixel.c`（像素风控件）、
`ui_pixel_math.c`（圆角数学，13 行，可主机测试）、`key_guard.h`（深睡唤醒键守卫，纯内联）、
`demo_radio.c`（NVS/netif/event loop 一次性准备）。

---

## 3. 构建体系

### 3.1 顶层 CMake

【事实】`CMakeLists.txt` 全文只有三行有效内容：

```cmake
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(FoloToy-AI-Passport)
```

不设置 `EXTRA_COMPONENT_DIRS`、不覆盖编译选项、不注入自定义 flash 参数。所有组件发现
依赖 IDF 默认规则（`components/` 自动纳入、`main` 为入口）。**这是刻意保持的最小构建面**，
意味着本项目也不应在其上叠加自定义 CMake 逻辑，除非有明确收益。

### 3.2 组件与依赖

【事实】`components/bsp/idf_component.yml`：

```yaml
dependencies:
  idf: ">=5.5.3,<5.6.0"
  lvgl/lvgl: "^9.5.0"
  espressif/esp_lvgl_port: "2.9.0"
  espressif/button: "4.2.0"
  espressif/esp_codec_dev: "1.6.2"
```

`dependencies.lock`（`manifest_hash: db570374…`，`target: esp32c3`，`version: 2.0.0`）锁定：

| 组件 | 版本 | 备注 |
| --- | --- | --- |
| `idf` | 5.5.3 | 精确锁定 |
| `lvgl/lvgl` | 9.5.0 | 满足 `^9.5.0` |
| `espressif/esp_lvgl_port` | 2.9.0 | 要求 `idf >=5.2` |
| `espressif/button` | 4.2.0 | 依赖 `cmake_utilities 1.1.1` |
| `espressif/esp_codec_dev` | 1.6.2 | 直接驱动 ES8311 |
| `espressif/cmake_utilities` | 1.1.1 | 传递依赖 |

`components/bsp/CMakeLists.txt` 的 `REQUIRES`：`driver esp_driver_i2c esp_driver_i2s esp_lcd
esp_lvgl_port button esp_adc esp_codec_dev`；`PRIV_REQUIRES esp_timer`。
`main/CMakeLists.txt` 的 `REQUIRES`：`bsp bt esp_event esp_hw_support esp_netif esp_timer esp_wifi nvs_flash`。

【事实】`main` 直接依赖 `bt`/`esp_wifi`，说明**无线协议栈由应用层持有**，BSP 不碰无线。
这与 Passport OS 的 L4/L6 划分一致，可直接沿用。

### 3.3 关键配置（`sdkconfig.defaults` 逐项）

【事实】

| 配置 | 值 | 作用/理由（源码注释） |
| --- | --- | --- |
| `CONFIG_IDF_TARGET` | `esp32c3` | 目标芯片 |
| `CONFIG_ESPTOOLPY_FLASHSIZE_8MB` | `y` | 8 MB Flash |
| `CONFIG_ESPTOOLPY_HEADER_FLASHSIZE_UPDATE` | `n` | 固定镜像头，便于 `merge-bin` |
| `CONFIG_PARTITION_TABLE_CUSTOM` | `y`，文件 `partitions.csv` | 自定义三行分区表 |
| `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG` | `y` | 控制台走原生 USB（GPIO18/19） |
| `CONFIG_ESP_CONSOLE_SECONDARY_NONE` | `y` | 禁用次级 UART 控制台 |
| `CONFIG_LV_COLOR_DEPTH_16` | `y` | RGB565 |
| `CONFIG_LV_DEF_REFR_PERIOD` | `20` | 目标 50 FPS 上限 |
| `CONFIG_LV_FONT_MONTSERRAT_14/20` | `y` | 仅两档字号，**不含中文字形** |
| `CONFIG_LV_USE_CLIB_MALLOC` | `y` | 弃用 24 KB 静态池，改用系统堆 |
| `CONFIG_FREERTOS_HZ` | `1000` | 1 ms tick，便于按键时序 |
| `CONFIG_BT_ENABLED` / `CONFIG_BT_NIMBLE_ENABLED` | `y` | NimBLE |
| `CONFIG_BT_NIMBLE_ROLE_CENTRAL/OBSERVER` | `n` | 只做 peripheral，省 RAM |
| `CONFIG_BT_NIMBLE_ROLE_PERIPHERAL/BROADCASTER` | `y` | 广播/连接 |
| `CONFIG_BT_NIMBLE_MAX_CONNECTIONS` | `1` | 单连接 |
| `CONFIG_BT_NIMBLE_NVS_PERSIST` | `n` | 不持久化绑定信息 |

【事实】`CONFIG_LV_USE_CLIB_MALLOC=y` 的注释记录了一次真实故障：24 KB 静态池在圆角蒙版
绘制时耗尽 → `lv_malloc` 返回 NULL → LVGL 断言死循环 → 饿死 IDLE → TWDT 冻屏。
这条注释比硬件指南的"24 KB 池"描述**更新**，是本项目内存设计的权威依据。

### 3.4 分区表

【事实】`partitions.csv`（与 `docs/development/engineering/firmware-layout.zh_CN.md` 完全一致）：

| 分区 | 类型 | 偏移 | 大小 | 说明 |
| --- | --- | ---: | ---: | --- |
| `nvs` | data/nvs | `0x9000` | `0x6000`（24 KB） | IDF 与应用键值存储 |
| `phy_init` | data/phy | `0xF000` | `0x1000`（4 KB） | PHY 校准数据 |
| `factory` | app/factory | `0x10000` | `0x7F0000`（~7.94 MB） | 唯一应用镜像，占满剩余空间 |

`0x10000 + 0x7F0000 = 0x800000`（8 MiB），与 Flash 容量精确对齐，无 OTA、无 SPIFFS、
无设备身份分区。

【建议】Passport OS 第一阶段**不改分区表**。理由：官方布局无冗余分区，改动会引入
"分区偏移与镜像不匹配"的烧录风险；等确定需要持久化文件（通知缓存、字体、音频素材）时，
再由 04 文档的"存储阶段"统一规划，并用 `validate.sh --firmware` 校验。

【待验证】NVS 24 KB 是否足够存放未来的通知队列、待办、设置。当前实测占用未知，
需在第一阶段加一次 `nvs_get_stats()` 打印后再决定是否扩到 64–128 KB。

### 3.5 构建与验证入口

【事实】`tools/validate.sh` 三种模式：

| 模式 | 内容 |
| --- | --- |
| `--static` | `check_repo.py`（结构与文档一致性）+ `check_glyphs.py`（字体缺字）+ `actionlint`（workflow 语法）+ 主机侧 C 测试（`cc -std=c11 -Wall -Wextra -Werror`，含 BSP/demo 桩） |
| `--firmware` | 在**隔离临时目录**用 `sdkconfig.defaults` 生成干净 `sdkconfig`，ESP-IDF 构建，`merge-bin`，校验分区表 MD5/边界/不重叠、镜像偏移与容量；成功后归档到 `build/firmware/<sha256>/` |
| 无参数 | 两者全跑 |

产物命名（【事实】）：

- 完整可刷镜像：`build/FoloToy-AI-Passport-full.bin`（含 bootloader + 分区表，从 `0x0` 写入）
- 应用单镜像：`build/FoloToy-AI-Passport.bin`（**不含** bootloader/分区表，禁止对外分发）
- 调试归档：`build/firmware/<full-bin-sha256>/`（含 ELF/MAP/分段镜像/`flash_args`/`manifest.json`）

【事实】`.github/workflows/build-firmware.yml` 使用 `espressif/esp-idf-ci-action` +
`esp_idf_version: v5.5.3`、`target: esp32c3`，执行 `./tools/validate.sh --firmware`，
仅上传 `build/FoloToy-AI-Passport-full.bin`。CI 与本地共用同一脚本。

【建议】Passport OS 保留这套门禁的三个原则：单一入口、隔离构建目录、产物必须可校验。
但**不复制** `check_repo.py` 的官方文档规则（双语文档、根目录白名单、技能索引），
那些是针对上游投稿的约束，对本项目是纯负担。第一阶段只需：`idf.py build` +
一条自定义的 `tools/check_build.py`（检查分区、镜像、`idf.py size` 关键项）。

### 3.6 工具链要求与本机现状

【事实】

| 项 | 要求 | 本机 |
| --- | --- | --- |
| ESP-IDF | 5.5.3（`>=5.5.3,<5.6.0`，lock 精确 5.5.3） | `<SDK_ROOT>/v6.1.1`、`<SDK_ROOT>/v6.0.1`，**无 5.5.3** |
| 工具目录 | 对应 5.5.3 的工具链 | `<IDF_TOOLS_PATH>/tools` 为 `espidf.constraints.v6.1.txt` |
| Python | IDF 自带 venv | 未激活 IDF 环境（`IDF_PATH` 为空） |
| ccache | 可选，`idf.py --ccache` | `<IDF_TOOLS_PATH>/dist/ccache-4.12.1` 存在 |

【事实】`<TOOLS>/IDF_v6.1.1_Powershell.lnk` 指向 6.1.1 环境；工作区自带的
`.agents/skills/ai-passport-build/SKILL.md` 也记录"当前项目曾使用 ESP-IDF 6.1.1 构建"——
那是指 **Muse SDK 项目**，不适用于本工程。

【结论】**（Phase 0 时）本机不具备编译官方工程的条件**，且按当次边界未安装。

> **2026-12-11 更新**：用户已授权并完成 ESP-IDF 5.5.3 安装（`<IDF_PATH>`），
> 与 6.0.1/6.1.1 并存。官方基线在此环境下完成干净构建，结果见 `docs/P1_BUILD_REPORT.md`。
> 本节保留原始缺口描述，作为"为什么必须先验证官方基线"的依据。

---

## 4. `main` 分支的实际用途

【事实】上游 `docs/README.zh_CN.md` 的关键提示：

> `main` 是最小可运行的**硬件测试基线**，不是成品应用。
> 二次开发必须重新设计 UI，禁止沿用当前 demo 测试菜单和页面。

【事实】`docs/fork-guide.zh_CN.md` 说明根目录刻意不放 `README.md`，留给 fork 者自行填写。

因此 `main` 的三个用途是明确的：

1. **硬件验收基线**：7 个测试页覆盖屏幕/按键/音频/电池/Wi-Fi/BLE/低功耗，是"硬件是否正常"的
   唯一参考。
2. **BSP 的参考实现**：`components/bsp` 的头文件契约 + 这些页面的调用方式，构成官方支持的
   使用范式。
3. **二次开发起点**：fork 后必须重写 UI，但可保留 BSP 与非 UI 逻辑。

【建议】Passport OS 不把 `main` 当作代码基线，而是：
- 保留官方仓库为**只读上游**，随时可对照；
- 自建 `PassportOS/` 工程，`components/bsp` 以**复制 + 锁 commit** 方式纳入（见第 8 节）；
- 官方 `main` 的 demo 页面仅作"硬件回归测试"保留在一个独立构建变体中，不进入产品固件。

---

## 5. 官方文档与技能体系

【事实】`AGENTS.zh_CN.md` 是唯一必读入口，按任务路由到具体文档；5 个必需技能
（`passport-develop`、`passport-setup`、`passport-build`、`passport-device-test`、`passport-debug`）
的权威源在 `skills/`，要求 AI 自行检查并安装、不得把安装工作推给用户。

【事实】事实来源优先级（`docs/development/ai-guide.zh_CN.md` §2）：

```
产品规格 / 实机测量 > bsp_pins.h > BSP 公开头文件与实现 > 硬件开发指南 > README 与示例
```

【建议】该优先级直接采用，作为 Passport OS 的文档纪律。补充一条本地规则：
**Passport OS 自有文档 > 上游文档**，仅当自有文档未覆盖时才回落到上游；两者冲突时，
以源码 + 实测为准，并回写自有文档。

【事实】官方文档存在与源码漂移的情况（00 文档 §5.3、02 文档 §8），说明"文档优先"必须
带上"源码复核"这个前置动作。

---

## 6. 测试资产

【事实】`tests/` 不依赖 ESP-IDF 即可编译运行，通过 `tests/*_stubs/` 提供
`driver/gpio.h`、`esp_lcd_types.h`、`iot_button.h`、`freertos/*`、`lvgl.h` 等桩头文件。

覆盖范围（按文件名）：

- BSP：`test_bsp_audio_recovery.c`、`test_bsp_battery.c`、`test_bsp_button.c`、
  `test_bsp_display_capture.c`、`test_bsp_display_rounding.c`、`test_bsp_es8311_sleep_check.c`、
  `test_bsp_lvgl_init.c`
- 应用逻辑：`test_demo_audio_runtime.c`、`test_demo_ble_runtime.c`、`test_demo_low_power_runtime.c`、
  `test_demo_navigation.c`、`test_demo_wifi_runtime.c`、`test_key_guard.c`、`test_ui_pixel_math.c`
- 契约/工具：`test_deep_sleep_contract.py`、`test_key_wake_contract.py`、`test_battery_profile.py`、
  `test_archive_firmware.py`、`test_verify_firmware.py`、`test_check_glyphs.py`、`test_check_repo.py`

【建议】这是本项目最值得继承的工程习惯：**把状态机、协议、时序判定写成纯 C，用桩编译**。
Passport OS 的 L4（输入解码、页面栈、通知队列）应从一开始就具备同样的可测试性。
代价低（一个 `cc` 命令），收益是避免"每次验证都要上板"。

---

## 7. 资源占用（已确认常量）

【事实】源码中可直接读出的内存项：

| 项 | 数值 | 出处 |
| --- | ---: | --- |
| LVGL 绘制缓冲 | `240 × 40 × 2 = 19200 B`，单缓冲，DMA | `bsp_display_lvgl.c:13, 93-94` |
| LVGL 内存分配器 | 系统堆（非静态池） | `sdkconfig.defaults` `CONFIG_LV_USE_CLIB_MALLOC` |
| I2S DMA | 6 descriptor × 240 frame | `bsp_audio.c:306-307` |
| I2S 缓冲上限 | `6 × 240 / 16000 = 90 ms` | 硬件指南 §8.1 推导 |
| 录音瞬时堆 | `16000 × 3 × 2 = 96000 B` | `demo_audio.c:76` |
| 按键任务栈 | 4096 B（`demo_input`） | `main.c:167` |
| 音频任务栈 | 4096 B | `demo_audio.c:167` |
| 低功耗任务栈 | 3072 B | `demo_low_power.c:274` |
| NimBLE host 栈 | `NIMBLE_HS_STACK_SIZE` | `demo_ble.c:148` |
| FreeRTOS tick | 1000 Hz | `sdkconfig.defaults` |

【事实】ESP32-C3 无 PSRAM，全部来自 400 KB SRAM。官方注释给出的经验值：系统堆约 130 KB 可用。

【建议】Passport OS L4/L5 的常驻预算初值（待第一阶段实测校准）：
Shell + 导航 ≤ 8 KB 堆、通知队列 ≤ 4 KB、字体（若加中文子集）单独核算、
单页 LVGL 对象数 ≤ 60 个。任何新增缓冲必须在 `idf.py size` 与运行时 `heap_caps_get_largest_free_block()`
两个维度同时通过。

---

## 8. 基线形态选择：fork 还是自建（决策待定）

### 方案 A：fork 官方仓库，在 `main` 上改造

- 优点：BSP 与上游同步成本最低（`git pull` 即可）；官方 `validate.sh` 直接可用；
  上游修复（如按键锁）自动获得。
- 缺点：必须承担官方文档规则（双语文档、根目录白名单、CHANGELOG 流程），
  否则 `check_repo.py` 天天报错；`main` 的 demo 代码会长期滞留；fork 关系容易被误认为
  "官方产品分支"。

### 方案 B：新建 `PassportOS` 工程，复制 `components/bsp` 并锁 commit（推荐）

- 优点：工程面干净，`main` 只放自己的 Shell/应用；文档与 CI 按自己的规则来；
  上游升级是一次可控的"替换 + 回归测试"动作，而不是隐式继承。
- 缺点：BSP 升级需手工同步；必须自己维护一份"BSP 与上游的差异记录"。

【建议】采用方案 B，并用三条纪律控制缺点：

1. `components/bsp/` 内**只允许**出现上游原文件；本地补丁放在 `patches/bsp/`，
   以 `git format-patch` 形式保存并在 `docs/phase0/` 登记。
2. 记录 `UPSTREAM.md`：commit、同步日期、跳过的提交及原因。
3. 每次同步后跑一次官方 `validate.sh --firmware`（在官方检出里），确认基线本身可编译，
   再替换本地 BSP——这样能区分"上游坏了"和"我们改坏了"。

---

## 9. 本章结论

1. 基线确定为 **GitHub `main` @ `c1edee1`**，Gitee 落后 26 个提交，不可作为唯一来源。
2. 构建体系极简：三层 CMake、5 个托管依赖、精确锁文件、三行分区表、单一验证入口。
   **不要在这套体系上增加复杂度。**
3. 硬约束是 **ESP-IDF 5.5.3**，本机缺失，是下一阶段第一个待办。
4. `main` 是硬件测试基线而非产品代码；Passport OS 必须自建 L4–L6。
5. 官方已具备的能力边界清楚：BSP 完整、无线仅示例、BLE 不可连接、无时间服务、无存储抽象。
6. 官方测试方法论（纯逻辑 + 桩编译）应作为本项目的强制习惯继承。
