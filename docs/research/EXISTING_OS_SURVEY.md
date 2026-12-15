# 既有开源系统调研 —— 逐仓库审查

> 日期：2026-12-13　调研目录：`<WORKSPACE>/research/`（独立于工程，只读克隆）
> 方法：不只读 README——逐仓审查源码结构、构建配置、依赖、应用接口、许可证与测试；
> 状态严格区分 **声称 / 源码实现 / 可编译 / 真机验证** 四级。
> 元数据来自 GitHub API（2026-12-13）。

## 0. 总览

| 仓库 | 定位 | 技术栈 | 代码量* | Stars | 最近推送 | 许可证 |
| --- | --- | --- | ---: | ---: | --- | --- |
| **manchunx7-bit/passport-os** | 完整产品固件 + Windows 伴侣 | ESP-IDF / C++ | 146,745 行 / 462 文件 | **78** | **2026-12-13（当天）** | MIT |
| weibaohui/aipassport-fw | 应用共享框架（AI+WiFi+流媒体） | ESP-IDF / C | 344,528 行† | 0 | 2026-10-07 | MIT |
| FoloToy/ai-passport-micropython | 官方 MicroPython 开发平台 | MicroPython | 233,511 行 | 3 | 2026-09-21 | MIT（API 标 NOASSERTION） |
| flxos-labs/flxos | ESP32 桌面级应用 OS | ESP-IDF / C++ | 35,104 行 | 5 | 2026-07-14 | **AGPL-3.0** |
| alexwwang/meta-pass | 多固件启动器（slot 池） | ESP-IDF / C | 25,290 行 | 5 | 2026-11-19 | MIT |
| ranshuo-ICer/AI-Passport | 工具箱（MicroPython OS + BLE PWA 小程序） | MicroPython + Web | 24,390 行 | 2 | 2026-09-20 | MIT |
| zh30/PassportOS | Rust no_std OS（Omarchy 风格 shell） | **Rust** | 19,383 行 | 2 | 2026-10-22 | MIT |
| yourtion/ai-passport-apps | 多应用固件（官方 bsp 作 git 依赖） | ESP-IDF / C | 2,037 行 | 0 | 2026-10-01 | **无 LICENSE** |

\* 排除 managed_components / lvgl / MicroPython 上游内核（py/lib/ports）。
† weibaohui 的大头是两份字体表（`app_font_16.c`/`app_font_24.c`），真实业务代码约 3–4 万行。

---

## 1. manchunx7-bit/passport-os（重点候选）

**定位**：把 AI Passport 打造成"随身智能终端与桌面伴侣"的完整产品固件，v0.2.0-rc.73（73 个 RC 迭代）。

### 1.1 四态判定

| 能力 | README 声称 | 源码实现 | 可编译 | 真机验证 |
| --- | --- | --- | --- | --- |
| 16 款应用（语音/音乐/电台/效率/游戏） | ✅ | ✅ `main/apps/`（xiaozhi、netease、podcast、audiobook、radio、pomodoro、reminders、lists、game…） | ✅（ESP-IDF 工程完整，`build.sh` + sdkconfig.defaults/diag） | ✅ README 含**实机截屏巡览 GIF**、预编译固件发布页 |
| 5 套主题 | ✅ | ✅ `DESIGN.md` 含完整色板（travel/classic/playful/neon/…） | ✅ | ✅ |
| 小智 AI 语音（28 项工具） | ✅ | ✅ `voice_intent.cc`、`device_control_mcp.cc` | ✅ | ✅（版本说明含对话修复记录） |
| QQ 音乐/网易云/播客/听书 | ✅ | ✅ 对应 app 目录齐全 | ✅ | ✅（release notes 记录断网恢复修复） |
| Windows 伴侣（Studio） | ✅ | ✅ `companion/`（device_client、firmware_flasher、pairing、muse_hub、desktop_pet、mic_monitor，含打包） | ✅（Python） | ✅（UDP 33334 局域网协议 + 串口截图） |
| 中文字体 | ✅ | ✅ `main/fonts/`（buddy_16/20/32 + gen 脚本 + 符号表） | ✅ | ✅（tests 有 `check_fonts.py`/`check_digit_font.py`/`check_title_glyphs.py`） |
| 电源（关机=deep sleep） | ✅ | ✅ `launcher/power.cc`：`esp_deep_sleep_enable_gpio_wakeup(GPIO0, LOW)` + 低电防误开机（UP 长按 0.8s） | ✅ | ✅ |
| 提醒调度 | ✅ | ✅ `apps/reminders/`：20 条容量、周重复规则、Pending/Done/Missed、`reminder_service` + MCP 接口 | ✅ | ✅ |
| 跨重启计时 | — | ✅ `launcher/timer_resume.h`：秒表/番茄钟 snapshot/rebase/持久化 | ✅ | 未证实 |
| BLE | 仅组件级 | ⚠️ 只有 `components/passport_muse/sdk/ble_server.c`（Muse 流式配件），**无手机 App BLE 互联** | — | — |
| Light Sleep | **未声称** | ❌ 未发现 `esp_light_sleep` 路径 | — | — |
| 动态应用安装 | 未声称 | ❌ 应用静态编译，但 **Studio 可远程开/关应用可见性**（ID 持久化掩码） | — | — |

### 1.2 架构与工程质量（源码实证）

- **应用模型**（`main/apps/app_base.h`）：`passport_app_t` 注册表——id（append-only，持久化）、中文名、标签、主题色、生命周期钩子 `init/start/stop/on_key/prepare_stop/on_back`。
  `prepare_stop`（协作式关停：worker 仍持网络/音频时返回 false）与 `on_back`（消费长 OK 做应用内导航）是**成熟设计**，正好对应我们 P2.5 的 `on_back` 钩子思想。
- **按键事件**：`CLICK/PRESS/RELEASE/LONG/LONG_UP/DOUBLE`，ADC 解析双击；`launcher/wake_gate.h` 的"唤醒吞一整轮按压尾巴"与我们 `svc_power` 的 `s_wake_key` **同一问题同一解法**。
- **分区表**：`nvs 24K + phy 4K + factory 4MB + cardid 16K + storage(SPIFFS) 2MB`——4MB app + 2MB 资源，与官方三行表不同（**换分区表**，注意我们的约束）。
- **测试**：`tests/` 50 个 Python 文件（字体覆盖、launcher 应用表、UI 字符串审计、audio/battery/companion mocks）——**测试文化在嵌入式项目里罕见**。
- **文档**：README（中英）、DESIGN.md（主题规范）、PRODUCT.md、docs/（AI_INSTALL、release notes）——文档纪律好。
- **依赖**：`components/` 内含 bsp、esp-wifi-connect、noise_core、passport_muse（自带 muse SDK），`dependencies.lock` 锁定——自包含（8 个 IDF 组件依赖，本机构建时经 component manager 下载成功）。
- **本机构建实证（2026-12-13，ESP-IDF 5.5.3 同版本）**：`idf.py build` 一次成功（0 修改源码）：
  **应用镜像 3,893,568 B（3.71 MB）**，其 4 MB factory 分区余 300,736 B（7%）；
  bootloader 21,136 B（余 35%）。对比我们 v0.2.1 的 720,528 B，它是 **5.4 倍**——
  代价换来 16 应用 + 音频 + 5 主题 + 伴侣协议。这同时证明：**其代码可编译性=硬事实**。

### 1.3 与我们目标的匹配度

| 我们的目标 | 匹配 |
| --- | --- |
| 实用功能终端 | ✅✅（功能面远超我们） |
| 低功耗 | ⚠️ 定位是"桌面伴侣/媒体终端"，Wi-Fi 常开（QQ音乐/电台/小智），**无 Light Sleep**；deep sleep 只做"关机" |
| BLE 手机互联 | ❌ **缺失**（伴侣走 Wi-Fi/UDP 局域网；BLE 只有 Muse 配件服务端） |
| 黑白简约界面 | ⚠️ 5 套主题是彩色设计系统，改黑白需要重做主题层（但主题层边界清晰，可行） |

### 1.4 许可与风险

MIT——可 fork、可闭源商用、可修改。风险：14.6 万行的理解成本；上游活跃（当天有提交），fork 后的合并策略要定；分区表与我们不同（迁移要换表）。

---

## 2. weibaohui/aipassport-fw

**定位**：应用共享框架（"新应用只写数据、屏幕、工具表，不碰框架"）。

- **亮点（源码实证）**：常驻 MCP server（JSON-RPC over TCP `POST /mcp`，~6KB 空闲成本，应用注册工具表即接入 AI 控制）；配网 captive portal（用完自卸载归还 ~10KB）；**流媒体管线**（HTTP(S)/HLS 直播轮换/ICY 元数据剥离/https 被掐自动镜像降级）——工程细节扎实；多 AP 回退 WiFi 引擎。
- **应用**：aipassport-radio（345 内置电台 + 23 MCP 工具）在独立仓库，GLM Usage Meter。
- **四态**：README 表格与源码模块一一对应（声称=实现）；可编译（完整 CMake/IDF 组件）；真机依赖外部应用仓，本仓未见截屏。
- **测试**：`tests/` 含 host 侧 mock（storage in-memory stub）——有测试意识。
- **许可证**：MIT。
- **价值**：MCP 工具表模式、流媒体管线、portal 自卸载是**可单独拆借的模块**。作为整机基座不如 passport-os 完整（无 UI 应用模型生态）。

## 3. FoloToy/ai-passport-micropython（官方）

**定位**：官方 MicroPython 开发工作区——"让不会编程的人用一句话让 AI 生成可穿戴应用"。

- **源码**：MicroPython 上游全量（ports/py/lib）+ `drivers/`（显示/按键/音频/电池/Wi-Fi/**Bluetooth** 基础 API）+ `examples/` + 中英双语文档 + CI 发布合并固件。
- **四态**：声称=实现（驱动与示例在）；可编译（CI 徽章 + release 固件）；真机=官方支持。
- **许可证**：文件为 MIT（GitHub API 标 NOASSERTION，应为识别问题）。
- **价值**：**路线 C 的官方基础**——BLE API 已有、动态应用=放 `main.py`。代价是 MicroPython 解释器开销（RAM/Flash/功耗）与复杂应用（媒体解码）的能力上限。

## 4. flxos-labs/flxos

**定位**：ESP32 家族的"嵌入式桌面操作系统"（profile 硬件定位 + 应用运行时 + 服务编排）。

- **源码**：Kernel/FlxApp/Applications/Apps/Services/Connectivity 分层清晰；Web 模拟器（浏览器可跑 UI）；CI 双徽章（build + code-quality）。
- **四态**：声称宏大；源码实现中（35K 行）；可编译（CI）；真机验证未见证据（模拟器为主）；最近推送 2026-07（**已 5 个月不活跃**）。
- **许可证**：**AGPL-3.0**——若产品闭源/商业化，使用其代码有传染性义务。**这是决定性负面因素**。
- **价值**：架构思想（app runtime / service orchestration / profile targeting）可借鉴；代码复用需法律评估，建议不复用。

## 5. alexwwang/meta-pass

**定位**：多固件启动器——刷一次，动态把剩余 flash 切成 slot 池装社区固件，菜单启动，不用整片重刷。

- **源码**：`install-slot/`、bootloader_components、动态 slot 表（MPSC carve records）、USB installer、mock 模式；文档含 release notes（v2.1.0：动态 slot、覆盖+删除、重启窗口重试）。
- **四态**：声称=实现（slot 布局文档与代码一致）；可编译；真机（发布页 linked plays，社区在用）。
- **许可证**：MIT。
- **价值**：**不解决应用框架问题**，解决"多固件共存"问题。对我们的意义：如果选路线 B/C 之一，meta-pass 思路可让"实验固件与正式固件共存"；但其分区魔改与我们"不动分区表"约束冲突，且不直接服务于最终产品形态。

## 6. ranshuo-ICer/AI-Passport

**定位**：工具箱双路线——路线 A 小智语音（ESP-IDF 预编译），**路线 B 自制 MicroPython PassportOS + Web Bluetooth 手机 PWA 推送小程序**。

- **源码**：`os/`（MicroPython 系统）、`miniapps/`（**19 个 Python 小程序**：snake、pet、beats、metronome、roulette、sentry、reaction、timer、battlog、memory…，含 `_bundle.py`/`_verify.py` 打包校验）、`pwa/`（Web Bluetooth 手机端，部署 GitHub Pages）、`windows/`、`upstream/`。
- **四态**：声称=实现（小程序与 PWA 都在）；可编译（MicroPython 源码构建 + 预编译固件）；真机（项目说明含实际使用流程）。
- **许可证**：MIT。
- **价值**：**路线 C 的实物证据**——"BLE 动态装 Python 应用"这条链已被打通（PWA 推送 + 小程序生态）。但项目 9 月后未更新（stars=2），属个人作品成熟度。

## 7. zh30/PassportOS（Rust）

**定位**：Rust `no_std` 固件 OS，Omarchy 式 shell（状态栏/统一启动器/tile/双工作区）。

- **源码**：`crates/`（Rust workspace）、`firmware/`、应用编译进镜像（无 ELF/WASM 加载器）；README 细节真实（"全屏浅色填充会花屏，大填充留在深色域"——真机踩坑记录）。
- **四态**：声称=实现；可编译（rust-toolchain 锁定、Cargo workspace）；真机（花屏记录佐证）。
- **许可证**：MIT。
- **价值**：工程质量感觉好，但 Rust 嵌入式生态与我们 C/ESP-IDF 资产不兼容，团队技能栈未知；功能面窄（shell + 少量应用）。**只适合借鉴交互设计**（双工作区、长按语义）。

## 8. yourtion/ai-passport-apps

**定位**：多应用固件自主产品仓，官方 bsp 以 git 依赖按 commit 引入（**不 in-tree 改 BSP**——与我们相反）。

- **源码**：launcher + apps + 共享组件 + 组合预设 + agent 工作流（仅 2,037 行，早期）；基线 commit 记录精确（2026-09-29 拷贝）。
- **四态**：声称=实现（小）；可编译；真机未证；**无 LICENSE 文件（法律上不可复用）**。
- **价值**：bsp-as-dependency 的工程管理思路值得记录；规模太小不构成复用对象。

---

## 9. 与我们现有 PassportOS 的横向事实

我们自己（对照用）：ESP-IDF 5.5.3 / C、黑白 UI、18 项回归测试 + 真机截帧、P3.1 STANDBY + **P3.2 Light Sleep/GPIO 唤醒实机闭环**、字库子集+构建守卫、官方三行分区表、0 业务应用、0 BLE、0 音频、0 提醒调度。**我们的独有实测资产**：低内存截帧、待机/唤醒 100 轮稳定性、GPIO0 唤醒第一手数据（任一键可唤醒——**与 passport-os 注释"仅 UP 可唤醒"矛盾，我们有 `cause=gpio` + OK 键 604mV 实证**）。
