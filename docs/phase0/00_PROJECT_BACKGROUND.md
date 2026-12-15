# 00 项目背景与总体目标

> 文档版本：Phase 0 / 2026-12-11
> 上游基线：FoloToy `ai-passport` @ `c1edee11d69904eb9ff5040f368ad4980f40eeb5`（2026-11-26）
> 本地官方检出：`<SDK_ROOT>/folotoy-ai-passport`（只读）
> 标记约定：【事实】= 已由源码/文档确认；【建议】= 本项目设计选择；【待验证】= 需实机或上游确认。

---

## 1. 项目定位

Passport OS 是在 FoloToy AI Passport 硬件上，用自有代码逐步构建的个人掌上设备系统。目标形态是
"早期诺基亚按键手机 + 现代智能手环"的结合体，而不是一个语音助手外壳。

【事实】官方 `main` 分支自述为"最小可运行的硬件测试基线，不是成品应用"，并且明确要求二次开发
必须重新设计 UI，禁止沿用 `main` 的测试菜单与 `ui_pixel` 界面外壳（`docs/README.zh_CN.md`）。
这意味着 Passport OS 不能靠裁剪官方 demo 得到，必须自建 Shell 与应用层。

【建议】把官方仓库当作**硬件事实来源 + BSP 提供方 + 工程规范来源**，而不是当作产品代码基线。
Passport OS 只在 L1–L3 依赖它，L4–L6 全部自研。

### 1.1 硬件事实核对

【事实】官方 `docs/hardware-design/specifications.zh_CN.md` 与 `bsp_pins.h` 可确认：

| 项 | 官方值 | 与任务书初步参数的关系 |
| --- | --- | --- |
| MCU | ESP32-C3，8 MB Flash，无 PSRAM | 一致；SRAM 400 KB 为芯片规格（文档未写） |
| 显示 | ST7789P3，240 × 320，RGB565 | 一致 |
| 按键 | UP/DOWN/OK 三键，GPIO0 电阻梯 | 一致；**共用一路 ADC，不能组合键** |
| 电源键 | 独立硬件电源键，0.5 s 开机 / ~2 s 关机 | 任务书"独立电源按键"确认 |
| 音频 | ES8311 + 内置麦克风/扬声器，功放常通（`PA_CTRL=-1`） | 一致 |
| 电池 | 500 mAh + CW2017（万锂 profile2 / XIL40X） | 一致 |
| 无线 | 2.4 GHz Wi-Fi 802.11 b/g/n；Bluetooth 5 LE | 一致 |
| 其他 | 被动 NTAG213（无 MCU 侧 API）、USB-C 5 V、60×95×8.5 mm、50 g | 任务书未提及 NFC |

【建议】NFC 标签是**无固件接口**的被动器件，Passport OS 不应规划"NFC 功能"，除非未来做手机碰一碰交互
（那属于 Android 侧读 NDEF，与固件无关）。


---

## 2. 目标能力（按依赖顺序重排）

用户列出的能力实际存在明确的依赖层次，直接平铺开发会导致返工。整理如下：

| 层 | 能力 | 依赖 |
| --- | --- | --- |
| 启动 | 上电启动、屏幕点亮、串口日志 | BSP display / console |
| 输入 | 三键事件（单击/长按/双击） | BSP button + 事件队列 |
| 状态 | 电量、时间、内存水位 | BSP battery + 系统时钟 |
| 外壳 | 锁屏、桌面、状态栏、菜单、设置 | 上述 + LVGL + 页面导航 |
| 离线应用 | 待办、闹钟、秒表、计时器、计算器、喝水提醒 | 外壳 + 数据存储 + 定时服务 |
| 设备互联 | BLE 通信、手机通知转发、遥控拍照、查找手机 | 自研 GATT 服务 + Android App |
| 网络 | 天气、时间校时、AI 助手 | BLE 代理优先，Wi-Fi 按需 |

【建议】先做"外壳 + 离线应用"，再谈 BLE。原因：当前官方基线**没有可连接的 BLE GATT 服务**
（见第 5 节），BLE 链路一旦提前介入，会把未定型的外壳和协议绑死。

---

## 3. 六层架构（作为项目宪法）

用户提出的分层是合理的，本阶段确认保留，但补两处边界说明。

```
L6 应用层      待办/闹钟/秒表/天气/AI…   只调用 L4 接口，不碰 GPIO/I2C/I2S
L5 系统外壳    锁屏/桌面/状态栏/菜单/设置  只调用 L4 + LVGL，不直接操作 BSP 驱动细节
L4 公共服务    输入/生命周期/导航/时间/存储/BLE/通知/电源/内存监控
L3 板级支持    FoloToy components/bsp    官方实现，按公开头文件调用
L2 基础依赖    ESP-IDF 5.5.3 / FreeRTOS / LVGL 9.5 / NimBLE / NVS / esp_lvgl_port
L1 硬件        ESP32-C3 + ST7789P3 + ES8311 + CW2017，不做硬件改动
```

两处边界补充：

1. **L3 不并入 L4。** 【事实】官方 BSP 已提供 `bsp_i2c`、`bsp_display`、`bsp_button`、
   `bsp_audio`、`bsp_battery`、`bsp_display_capture` 六个公开头文件；L4 应在其上做事件化与
   生命周期管理，而不是复制驱动。
2. **L5 与 L4 之间必须有"页面契约"。** 【建议】L5 只依赖 `app_t`（enter/exit/key/start/stop）
   一类抽象，不直接持有 `lv_obj_t*` 之外的系统资源；L4 负责在页面切换时执行"停任务→删页面"
   的有序关闭。这个顺序在官方 demo 里已被验证为必须（见 03 文档第 5 节）。

---

## 4. 与官方基线的产品差异（必须提前承认）

| 维度 | 官方 `main` | Passport OS | 影响 |
| --- | --- | --- | --- |
| UI | 7 项测试菜单 + `ui_pixel` 卡通风外壳 | 诺基亚风格状态机 Shell | 官方 UI 全部弃用，仅复用 LVGL 与 `ui_pixel_math` 类纯计算 |
| 导航 | `UP/DOWN` 移动、`OK` 进入、`OK` 长按返回 | 全局键语义表 + 页面内局部语义 | 需自建 focus/栈管理，官方 `demo_navigation` 只作参考 |
| BLE | 仅不可连接广播（`BLE_GAP_CONN_MODE_NON`） | 可连接 GATT + 手机 App | **官方无现成实现**，属于新增工程量最大的一块 |
| 网络 | Wi-Fi 扫描页（按需启停） | BLE 代理优先，Wi-Fi 按需 | 可复用官方启停顺序与回滚写法 |
| 电源 | 手动触发 2 s light / 5 s deep sleep 的演示页 | 息屏、自动休眠、按键唤醒 | 需在 BSP 终端接口之上做策略层 |
| 时间 | 无 RTC、无 SNTP | 本地时钟 + 手机校时 | 需新建设计，见 04 文档 |

---

## 5. 本阶段已确认的三个关键约束（对后续方案有决定性影响）

### 5.1 工具链版本是硬约束，且本机不满足

【事实】`components/bsp/idf_component.yml` 要求 `idf: ">=5.5.3,<5.6.0"`；`dependencies.lock`
锁定 `idf 5.5.3`；`AGENTS.zh_CN.md`、`build-and-test.zh_CN.md`、硬件指南均要求 ESP-IDF 5.5.3。

【事实】本机现有 ESP-IDF 只有 `<SDK_ROOT>/v6.1.1/esp-idf`（v6.1.1）与 `<SDK_ROOT>/v6.0.1/esp-idf`
（v6.0.1），工具目录为 `<IDF_TOOLS_PATH>/tools/espidf.constraints.v6.1.txt`，**没有 5.5.3**。

【建议】Phase 1 的第一件事是并行安装 5.5.3（不覆盖 6.1.1），而不是尝试用 6.x 编译。
`>=5.5.3,<5.6.0` 会直接拒绝 6.x；强行改 manifest 属于篡改上游依赖约束，会把后续所有
"编译失败"变成无法归因的噪声。本阶段按边界要求**未安装**。

### 5.2 官方 BLE 示例不可连接，手机互联需从零设计

【事实】`main/demo_ble.c:54-60` 使用 `params.conn_mode = BLE_GAP_CONN_MODE_NON` 启动广播，
只做"手机能扫到 `FoloPassport`"；`ble_svc_gatt_init()` 未注册任何自定义 service/characteristic。

【建议】Passport OS 的 BLE 层是新增模块，不能称为"复用官方 BLE"。可复用的只有：
NimBLE 启停顺序、host 任务自持与有界停止握手、初始化失败回滚路径（`demo_ble.c:105-218`）。

### 5.3 官方文档与源码存在若干不一致，必须以源码为准

【事实】抽样核对发现的漂移（详见 02 文档第 8 节）：

| 项 | 官方文档说法 | 源码实际 |
| --- | --- | --- |
| LVGL 绘制缓冲 | `240 × 20`，约 9.6 KB | `BSP_LVGL_DRAW_BUFFER_LINES 40`，`240×40×2 = 19200 B`（`bsp_display_lvgl.c:13,93`） |
| LVGL 内存池 | 内部池 24 KB | `CONFIG_LV_USE_CLIB_MALLOC=y`，改用系统堆（`sdkconfig.defaults`） |
| 圆角遮罩注释 | 依赖 24 KB 池 | 源码注释仍写 24 KB 池，与实际配置不符（`bsp_display_lvgl.c:125-127`） |

【建议】把"文档说法"一律降级为线索，任何内存预算以 `sdkconfig.defaults` + 源码常量 +
`idf.py size` 实测为准。

---

## 6. 开发原则（细化到可执行）

用户列的 14 条原则全部保留。为便于逐条验收，补充判定标准：

| 原则 | 可执行判定 |
| --- | --- |
| 从最小系统开始 | 每个阶段结束时 `idf.py build` + 上板启动通过；未完成前不进入下一阶段 |
| 不提前引入依赖 | 新增 `idf_component.yml` 条目必须写明"当前哪个需求需要它" |
| 复用 BSP | 应用层代码中不出现 `gpio_*`、`i2c_*`、`i2s_*`、`esp_lcd_*` 直接调用 |
| 边界清晰 | L6 不得 include `bsp_*.h`，只能 include L4 的 `sys_*.h` |
| 不做无谓抽象 | 一个接口只有一个实现时不引入 vtable/ops 结构 |
| 不提前实现 | 未列入当前阶段验收清单的功能不写代码 |
| 不擅自大重构 | 对 `components/bsp/**` 的改动必须是"新增文件"或"可解释的最小补丁" |
| 不用临时补丁掩盖问题 | 禁止用 `vTaskDelay` 掩盖竞态、用 `esp_restart()` 掩盖资源泄漏 |
| 每次修改可解释 | 提交信息包含：目的、原理、依赖、影响面、验证方式 |
| 每阶段可独立编译验证 | 阶段分支必须能单独 `validate.sh --static` 通过 |
| Git 可恢复 | 每个阶段一个 `phase/*` 分支 + 一个可回退 tag |
| 不动 eFuse/身份/安全 | 不执行 `espefuse`，不写 `cardid` 分区，不整片擦除 |
| 密钥不入仓 | `.gitignore` 覆盖 `sdkconfig`、`build/`、`*.pem`、`Backup/**` |
| 以可维护性衡量 | 新增文件超过 400 行时，评审是否应拆分 |

---

## 7. 本阶段（Phase 0）做了什么、没做什么

**做了：**

- 克隆官方仓库并确认 GitHub / Gitee 双远端差异，锁定基线 commit。
- 完整阅读官方 `AGENTS.zh_CN.md`、`docs/development/**`、`docs/hardware-design/**`、
  `skills/**`、`components/bsp/**`、`main/**`、构建与分区配置。
- 逐函数核对 BSP 公开接口与实现，追踪 `app_main` 到任务、事件、页面、休眠的真实调用链。
- 检查本地工具链、已存在的 Muse SDK 检出与官方 Windows 工具，判定可复用与缺口。
- 同步官方提示文档与 5 个必需技能到 `docs/upstream/`。
- 产出 01–05 五份分析文档与本文档。

**没做（按边界要求）：**

- 未修改官方源码，未创建任何 Passport OS 模块或业务功能。
- 未安装或切换工具链（因此**没有编译过官方工程**，所有构建结论来自配置与脚本阅读）。
- 未连接设备、未擦除 Flash、未烧录。
- 未合并任何 `demo/*` 分支。

**因此本阶段的验证状态是：**

```
Build: NOT RUN（本机无 ESP-IDF 5.5.3）
Host tests: NOT RUN
Device tests: NOT RUN
Unverified: 官方工程能否在本机 5.5.3 环境一次编译通过；实机屏幕/按键/电量读数与文档是否一致
```

---

## 8. 与既有工作区资产的关系

【事实】工作区现状：

| 路径 | 内容 | 与 Passport OS 的关系 |
| --- | --- | --- |
| `<WORKSPACE>/.agents/skills/` | `ai-passport-build`、`ai-passport-flash` | 面向 **Muse SDK** 的编译/刷机技能，可作烧录流程参考，不适用于官方 BSP 工程 |
| `<WORKSPACE>/Folotoy/` | 官方 Windows 刷机工具 0.9.1、两次备份 | 保留下载与回刷手段；备份含设备身份，禁止入库 |
| `<SDK_ROOT>/muse-passport-official-e1daf8d6/` | `facebookincubator/muse-gadget-sdk` @ `e1daf8d6` | **不同上游**，含 `ai_passport` 板型与大而全的语音/头像框架，不并入本项目 |
| `<SDK_ROOT>/falkowing-passport-664f5c2/` | `FalkoWing/muse-passport` fork | 同上，仅作参考 |

【建议】明确区分两条技术路线：Muse Gadget SDK（一体化 AI 玩具框架，ESP-IDF 6.1.1）
与 FoloToy `ai-passport`（薄 BSP + 硬件测试基线，ESP-IDF 5.5.3）。Passport OS 走后者。
混用会导致工具链、分区表、驱动模型三者互相冲突。

---

## 9. 下一步决策点（等待确认）

> **2026-12-11 更新**：以下 4 项已由用户决策关闭，结论见 `06_DECISION_LOG.md`。
> 本节保留原始提问以说明当时的判断依据。

1. **工具链**：是否授权在 `<SDK_ROOT>` 下并行安装 ESP-IDF 5.5.3（保留 6.1.1）。
2. **基线形态**：Passport OS 是 fork 官方仓库后改造，还是新建仓库并只复制 `components/bsp`。
   （01 文档第 8 节给出两种方案的取舍。）
3. **第一阶段范围**：是否按 05 文档的"最小系统"落地，即只保留启动/显示/三键/电量/日志/内存监控。
4. **UI 风格确认**：诺基亚功能机的具体参照（字号、单色 vs 彩色、列表密度），影响 L5 的
   布局常量与字体选型。
