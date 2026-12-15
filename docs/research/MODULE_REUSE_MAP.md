# 模块复用映射（SDK v1.0 口径 · 2026-12-14 修订）

> **修订背景**：项目目标从"完整终端产品"调整为"可冻结的 SDK 底座（SDK v1.0）"；技术路线从上一版的
> "B fork 为主干"调整为**保留现有 PassportOS 底座 + 模块级开源复用**（D73/D75）。
> 本文按 SDK v1.0 的功能模块（ROADMAP §3）逐项给出复用判定，取代旧版"以 fork 为前提"的映射。
>
> 分类：**[直接复用]** 组件/库/小改即用 · **[逻辑移植]** 取设计与算法，改写成 C 接入现有工程 ·
> **[需适配]** 架构可借，接口/耦合要改造 · **[仅借鉴]** 学设计不动代码 · **[不复用]** 许可/生态/不适用 ·
> **[现有]** 我们已实现且已验证，不重做。

## 0. 审查范围与许可前提

| 来源 | 许可 | 可用性 |
| --- | --- | --- |
| manchunx7-bit/passport-os | MIT | 代码可复用（C++ 工程，按文件/逻辑提取） |
| weibaohui/aipassport-fw | MIT | 代码可复用 |
| ranshuo-ICer/AI-Passport | 仓库有 LICENSE | 其固件是 MicroPython，**协议文档**可借鉴，代码不直接复用 |
| yourtion/ai-passport-apps | **无 LICENSE** | **不复用代码**，仅阅读学习 |
| flxos-labs/flxos | **AGPL-3.0** | **不复用**（传染） |
| zh30/PassportOS | Rust 生态 | 不复用（生态不匹配） |
| FoloToy 官方 BSP/示例/MicroPython | 官方 | BSP 参考与音频初始化参考；mpy 代码不直接进 C 工程 |
| ESP-IDF / Espressif 组件 | Apache-2.0 | **优先复用**（NimBLE、esp_ota、esp_codec_dev、NVS、esp_timer） |
| Nordic Android BLE Library | Apache-2.0 | **直接复用**（Android 端） |

关键代码事实（实测行数，供工作量估算引用）：
- passport-os `launcher/app_registry` 883+78 行（C++，含 Studio 可见性、小智/音乐耦合——**只取注册与生命周期内核**）；
- `apps/reminders` 合计 993 行（`reminder_core` 纯逻辑 + `reminder_service` NVS/告警；**core 为移植重点**）；
- `launcher/timer_resume` 70 行（C++，小而完整）；
- `boot_chime + ui_sfx` 358 行（纯 C，可整块搬）；
- 音频 codec 驱动来自官方组件 `espressif__esp_codec_dev`（含 ES8311），**不是第三方私有代码**。

## 1. 逐模块判定（对应 SDK v1.0 范围 §5.1–5.9）

### 5.1 应用开发框架

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| 静态注册表（id/名称/菜单/启停） | passport-os `app_registry` | **[逻辑移植]** | 取注册表语义（追加式 ID、生命周期、`prepare_stop` 协作关停）；剥掉 Studio 可见性、小智/音乐切换等产品耦合。我们 `ui_page_t` 已有 `on_create/on_destroy/on_key/on_tick/on_back`，缺的是"应用 ID + 菜单注册 + 应用数据命名空间"。预计 C 实现 300–500 行 |
| 页面生命周期/输入分发 | 现有 `ui_page.h` / `nav` | **[现有]** | D44–D51 按键语义、锁屏拦截保持不动；应用层拿到的是过滤后的键事件 |
| 公共 UI 组件 | 现有 `ui_kit` / `ui_list_math` | **[现有]** | 列表、聚焦方框、逐行滚动、首尾循环直接开放给应用 |
| 协作关停复杂度 | passport-os | **[仅借鉴]** | 它的 worker 退让模型（音频/网络句柄归还）供音频服务设计参考 |

### 5.2 BLE 系统服务

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| NimBLE 协议栈 | ESP-IDF | **[直接复用]** | 官方组件；主机模式不动，做外围 GATT 服务 |
| GATT 服务/协议设计 | ranshuo `docs/ble-protocol.md` | **[仅借鉴]** | UUID 结构、广播分包（flags+服务 UUID 主包、名字进扫描响应）、MTU 协商、显式特征缓冲、分片与 512B 写上限等**真机教训**直接进我们协议文档 |
| 双向收发/消息分发 | — | **[自研]** | 帧格式（长度+类型+序号+CRC 或 TLV）+ 分发器，约 600–900 行 |
| 时间同步 | 现有 `svc_time` | **[现有+接线]** | `svc_time_set()` 已声明"未来 BLE 走这里"，直接对接 |
| 配对/安全 | NimBLE SMP | **[直接复用]** | Just Works 起步，接口留加密升级位 |

### 5.3 Android 基础客户端

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| BLE 库 | Nordic Android BLE Library | **[直接复用]** | Apache-2.0，成熟稳定 |
| 扫描/连接/收发/校时 UI | — | **[自研]** | 轻量单 Activity 调试客户端；ranshuo PWA 的交互流程**[仅借鉴]** |

### 5.4 音频系统服务

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| ES8311 codec 驱动 | `espressif__esp_codec_dev`（官方组件） | **[直接复用]** | 与 passport-os 用的同一组件；加 idf 依赖即可，无需抄代码 |
| I2S 初始化/板级音频 | FoloToy 官方 BSP 示例 / passport-os bsp | **[需适配]** | 引脚与时序参考官方；封装进我们 `components/bsp` 补丁体系 |
| 录音/PCM 播放/音量/释放 | — | **[自研]** | 薄服务层（esp_codec_dev + esp_driver_i2s），约 800–1200 行 |
| 提示音/UI 音效 | passport-os `boot_chime`/`ui_sfx`/`ui_sfx_pcm.inc` | **[直接复用-移植]** | 纯 C 358 行，PCM 数组+播放循环，整块搬 |
| 流媒体管线（HLS/ICY） | weibaohui | **[仅借鉴]** | SDK v1.0 不做流媒体；未来做媒体应用再取（MIT，模块化） |

### 5.5 应用数据存储

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| 系统配置 NVS | 现有 `svc_config` | **[现有]** | 5 键 + 同值不写，保持 |
| 文件系统 | `joltwallet__littlefs` 或 IDF SPIFFS | **[直接复用-组件]** | 不自研 FS；LittleFS 断电一致性更好，S5 用真实需求定 |
| 统一存储接口（系统/应用配置/数据/资源） | passport-os storage 分层思想 | **[逻辑移植]** | 命名空间封装 NVS + FS 挂载，约 300–500 行 |

### 5.6 动态中文字库

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| 成品动态字库模块 | **8 仓库均无**（逐一搜过：全部是静态 `lv_font_conv` 生成的 C 数组） | **[自研]** | 这是 SDK v1.0 唯一"无现成可抄"的显示能力 |
| LVGL 自定义字体接口 | LVGL 9 官方 `lv_font_t` 回调 | **[直接复用-接口]** | `get_glyph_bitmap/dsc` 挂 Flash 点阵读取 |
| 点阵字库数据 | HZK16 规范/GB2312 点阵（公有格式） | **[直接复用-数据]** | 16px 常用汉字 ≈ 250–270KB 量级；进 Flash 分区或资源段 |
| 加载器 + 字形缓存 + 工具链 | — | **[自研]** | 加载器/缓存约 400–600 行；`gen_fonts.sh` 扩展出 blob 生成；两级方案（常用 3500 字全覆盖 + 扩展按需） |

### 5.7 提醒与定时服务

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| 提醒核心（规则/循环/状态机） | passport-os `reminder_core` | **[逻辑移植]** | 993 行里的纯逻辑部分（`RepeatRule`/`next_occurrence`/校验/本地时间解析）改写成 C，约 600–800 行；**边界测试用例一并移植** |
| 提醒存储与告警 UI | passport-os `reminder_service` | **[需适配]** | 持久化走我们的存储接口，告警走我们的 nav/锁屏 |
| 计时器跨重启 | passport-os `timer_resume` | **[逻辑移植]** | 70 行 snapshot/rebase 思想 |
| RTC/定时/唤醒 | ESP-IDF `esp_timer`/RTC + 我们 P3.2 | **[现有+接线]** | Light Sleep 定时唤醒已实机验证（timer 2.00s）；Deep Sleep 定时唤醒按需补 |

### 5.8 OTA

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| OTA 核心（双分区/回滚/校验） | ESP-IDF `esp_ota_ops` | **[直接复用]** | 官方机制，不自研 |
| 固件传输（BLE 分片） | ranshuo 分片教训 / esp-idf 示例 | **[仅借鉴+自研]** | 复用我们 BLE 服务做传输通道；协议借鉴其分片重试 |
| 分区布局 | — | **[自研-设计]** | 8MB 已全开放（D74），方案见 ROADMAP §4，S7 定稿 |

### 5.9 低功耗集成

| 件 | 来源 | 判定 | 说明 |
| --- | --- | --- | --- |
| STANDBY/面板休眠/GPIO 唤醒 | 现有 P3.1/P3.2 | **[现有-我们更强]** | 唯一真机闭环（D72 `cause=gpio`）；不重做 |
| 休眠条件与资源管理 | — | **[自研]** | "睡眠许可"汇聚层（谁在持锁：BLE 连接/录音/传输/背光），避免多模块抢 `esp_pm`；约 400–600 行 |
| wake_gate 吞一轮输入 | passport-os `wake_gate` | **[仅借鉴]** | 与我们 `s_wake_key` 同解，保持现有实现 |

## 2. 汇总账本

| 判定 | 模块 |
| --- | --- |
| **[现有]**（不重做） | UI 框架/列表/菜单/锁屏/设置、按键语义、电源状态机、Light Sleep 唤醒、NVS 配置、时间服务、截帧/回归/守卫 |
| **[直接复用]**（组件/小改） | NimBLE、esp_ota、esp_codec_dev（ES8311）、esp_timer、LittleFS/SPIFFS 组件、Nordic Android BLE 库、LVGL 字体回调接口、HZK 点阵数据、ui_sfx/boot_chime（358 行 C） |
| **[逻辑移植]**（取设计改写 C） | 应用注册表（passport-os，300–500 行）、reminder_core（600–800 行）、timer_resume（≈70 行）、存储分层（300–500 行） |
| **[需适配]** | 提醒存储/告警 UI、板级音频初始化（官方 BSP 参考） |
| **[仅借鉴]** | ranshuo BLE 协议与 MTU/分片教训、weibaohui 流媒体管线（远期）、passport-os 协作关停与 wake_gate、yourtion 应用结构（只读学习） |
| **[不复用]** | flxos 代码（AGPL）、yourtion 代码（无 LICENSE）、zh30 代码（Rust）、ranshuo 固件代码（MicroPython）、FoloToy mpy 代码 |
| **[自研]**（SDK 新增） | BLE 服务与协议、Android 客户端、音频服务薄层、动态字库加载器、调度服务、OTA 传输、低功耗资源汇聚、示例应用×7、全套文档 |

## 3. 与旧版差异（决策变化的影响）

1. **passport-os 从"迁移目标"降为"器官捐献者"**：不再 fork 其 14.6 万行树，只取注册表语义、提醒核心、计时器恢复、UI 音效四处。上一版"4–6 周嫁接"清单中真正保留的是 #7 BLE（新建）与低功耗移植——低功耗不用移植了（已在我们手里）。
2. **C++ 不进主干**：passport-os 可复用部分全部是 C++ 文件，我们工程是 C（LVGL/IDF 服务均为 C 风格接口）。判定为**[逻辑移植]**而非直接编译，避免为 3 个模块引入 C++ 运行时与两套构建风格。
3. **动态字库确认无现成模块**：8 仓审查 + 全库关键词搜索均无 Flash 动态字形实现，此项必须自研（技术路径成熟，风险在工作量不在可行性）。
4. **Flash 约束消失后的连锁**：旧版"分区表迁回三行"工作项作废；SPIFFS/LittleFS 资源分区、双 OTA 槽、字库分区都成为合法设计变量（D74）。

## 4. 最重要的三个结论

1. **复用主战场是"组件与逻辑"，不是"工程"**：ESP-IDF/Espressif 官方组件覆盖 BLE、OTA、音频驱动、文件系统、定时器；第三方补的是提醒算法、音效资产、协议教训三块。
2. **真正要写的新代码集中在 6 处**（BLE 服务、Android 客户端、音频薄层、动态字库、调度服务、低功耗汇聚），合计约 6–9 千行——小于 fork 精简的理解成本，且每一行都在我们自己的质量纪律内。
3. **我们最强资产的角色变了**：以前是"给 fork 做嫁接"，现在是"直接成为 SDK 的低功耗与质量基座"——P3.1/P3.2、18 项回归、守卫体系原样升格为 SDK v1.0 的冻结验收基础。
