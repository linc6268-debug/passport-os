# PassportOS 项目总结与文件清单

> 更新：2026-12-13 更新。正式基线 v0.2.0，P3.2 定时浅睡首次实测成功，USB 输入 12/12，设备已恢复 P3.1 正式版。
> 工程根目录：`<PROJECT>`
> 设备：FoloToy AI Passport（ESP32-C3 / 8 MB / 240×320）

---

# 第一部分　现在做到哪里

## 1. 一句话

**开机直达菜单**，六行列表逐行滚动。设置可调亮度、自动熄屏、时间和时区。
长按 UP 锁屏。待机后第一按只亮屏，下一次任意键短按才解锁。
正式版待机时面板休眠，CPU 仍运行。调试实验见 [P3.2 节点记录](phase3/P3.2_LOG.md)。

## 2. 分层现状

| 层 | 内容 | 状态 |
| --- | --- | --- |
| L1 硬件 | ESP32-C3、ST7789P3、三键 ADC 阶梯、CW2017、ES8311 | 不改动 |
| L2 依赖 | ESP-IDF 5.5.3、LVGL 9.5.0、esp_lvgl_port 2.9.0、button 4.2.0 | 锁定；codec/BT/WiFi 未链接 |
| L3 BSP | 正式基线调整释放延时，增加可逆面板休眠 | 稳定 |
| L4 服务 | 输入边沿事件、导航栈、电量、堆监控、时间（含字段校时/时区）、配置、电源/背光 | 可用 |
| L5 外壳 | 页面骨架、列表（含**数值聚焦框**）、时钟块、锁屏、菜单、**设置（就地编辑 + 校时页 + 关于）**、诊断 | 可用 |
| L6 应用 | 无 | 未开始 |

## 3. 阶段进展

| 阶段 | 提交 | 内容 | 验证 |
| --- | --- | --- | --- |
| Phase 0 | — | 官方调研、6 份认知文档、上游同步 | 文档完成 |
| P1 | `10f621e` | 启动/显示/三键/电量/日志/内存监控 | 真机通过 |
| P2.1 | `b961ca3` | `ui_frame` + `ui_list` 公共组件 | 真机通过 |
| P2.2 | `c0bb12e` | 导航栈、1 Hz 心跳、菜单↔诊断 | 真机通过 |
| 输入修正 | `0be91ed` | 按下/松开边沿模型 | 真机通过（40/65 ms） |
| P2.3 | `a2360f9` | 时间服务、配置存储、状态栏时间 | 大部分验证 |
| P2.4 | `6a76428` | 桌面、锁屏、中文界面、电源管理 | 逻辑全通，视觉项待目视 |
| P2.5 | `5569e8b` 起 | 设置（就地编辑/校时/关于）、配置驱动电源、字库守卫 | 逻辑全通 |
| P2.6 | v0.1.0 | 真机截帧、回归测试、视觉修正、稳定冻结 | **15 项自动化 + 12 张截图；功耗与手感 NOT RUN** |
| v0.1.1 | `5c075f4` | **取消桌面层**：开机直达菜单，菜单 `OK 长按` 无动作 | Device 15 项 + 截图 |
| v0.1.2 | `b750d15` | **布局优化**：行高 38、可见 6 行、列表居中、锁屏时钟居中 | 像素扫描 + 15 项回归 |
| v0.1.3 | `8c9acc3` | **列表逐行滚动**：top 只 ±1，末项贴底不空行 | 17 项回归（新增滚动用例） |
| P3.1 | v0.2.0 / c5dc26f | **可逆待机基础**：STANDBY（面板睡眠+UI 暂停+后台降频+先锁屏再熄面板）；纠正 ADC 唤醒判断 | **18 项回归 / 100 轮待机唤醒** |
| P3.2 | 本地实验 | pin / unplug / last、USB 模拟分压，在线 nap 拒绝，默认关闭 | [分节点结果](phase3/P3.2_LOG.md) |

## 4. 历史资源（v0.1.0，v0.2.0 见 P3.2 节点记录）

| 指标 | 值 |
| --- | ---: |
| 镜像 | 720,560 B（分区 7.94 MB，约 91% 空闲） |
| Flash Code / Data | 505,948 / 137,988 |
| DRAM | 83,190 B（25.89%） |
| 启动到就绪 | ≈ 419 ms |
| 运行时 free / largest | 238.1 KB / **112.0 KB** |
| 常驻任务 | 6 个 |
| 手写代码 | 4,467 行（+ 生成字库 6,903 行） |

调试构建（`-DPASSPORT_DEBUG_TOOLS=ON`，**不发版**）：镜像 724,496 B、Free Heap 224.6 KB、静态 RAM +19.7 KB。

## 5. 做了什么

**外壳与交互**
- 菜单：纵向列表，选中反白，返回后**恢复上次选中项**
- 根页 = **菜单**（v0.1.1 起取消桌面层）：开机直达，`OK 长按` 在菜单上无动作
- 布局（v0.1.2）：列表行高 38 px、一屏 6 行（校时页含「保存」全显）、列表与锁屏时钟近似垂直居中
- 滚动（v0.1.3）：列表**逐行滚动**（top 只 ±1），末项贴底、尾部不空行
- 待机（P3.1）：**STANDBY** = 背光 0 + 面板 Sleep In + UI 暂停 + 后台降频；进入即锁屏（先锁屏再熄面板）；唤醒 SLPOUT→重绘→背光；`z` 调试命令可立即触发
- 锁屏：标题「已锁定」+ 大时钟 + 日期 + 星期；**任意键短按**解锁直达菜单；长按无动作；熄屏第一下只亮屏
- 输入：方向键按下即动、OK 松开即动；熄屏后第一按只唤醒且整轮吞掉
- 电源：80% 亮度、20 s 暗屏（10%）、30 s 熄屏并自动锁屏；无新增任务/定时器

**设置（P2.5）**
- 五项：亮度（10–100，步长 10）、自动熄屏（15/30/60/120/300/永不）、日期时间（五字段手动校时）、
  时区（−12:00…+14:00，步长 30 分钟）、关于（版本/构建/芯片/IDF/LVGL/Flash）
- 亮度/熄屏/时区**就地编辑**：`OK` 进入 → `UP/DOWN` 调整（立即生效）→ `OK` 确认写 NVS，`OK 长按` 取消恢复
- 暗屏时刻 = 熄屏 × 2/3，保证不会晚于熄屏；「永不」时不暗屏、不熄屏、不自动锁屏
- 熄屏/暗屏时按键**既点亮也执行动作**（不再吞事件）
- 编辑时右值带 2 px 方框（反白行黑框/普通行白框），`ui_list_set_value_focus()` 实现
- 列表、就地编辑、校时页共用同一套键语义：`UP` 增/上移，`DOWN` 减/下移

**调试与验收（P2.6）**
- 真机截帧：分带重绘 + 逐块串口传输，常驻 19.7 KB，**不需要 153,600 B 整屏缓冲**；11 张界面截图在 `docs/phase2/screenshots/`（含锁屏一张）
- 回归测试：串口命令通道（`u d U o O c s`）+ 15 项断言式用例，`tools/run_tests.py`
- 长跑采样：`tools/soak.py`（20 分钟 / 40 次，`docs/phase2/soak.csv`）

**服务**
- 时间：`settimeofday/time/localtime_r/strftime/tzset` 薄封装；未校时显示占位符；每小时落盘
- 配置：NVS 单入口，5 个键 + 版本，范围夹紧，值不变不写，NVS 失败不擦分区
- 状态栏：时间与电量由 `ui_kit_refresh_status()` 统一写入

**中文字库**
- Noto Sans SC（OFL）子集：93 汉字 + 95 ASCII（可见全集）× 14/20 px，加 64 px 数字子集
- `tools/gen_fonts.sh` 生成；`tools/check_glyphs.py` **已接入构建**（`passport_font_check`），
  缺字直接编译失败，不再出现"屏幕上空白/方框"
- 整包 CJK 不可行：14 px ≈ 2.3 MB + 20 px ≈ 4.4 MB，合计约 6.7 MB（app 分区 85%）

## 6. 没做的

| 项 | 阶段 |
| --- | --- |
| 自动浅睡与深睡 | P3.2 仅提供手动浅睡实验 |
| BLE 与 Android App | P3 后 |
| 音频、Wi-Fi、AI 与应用层 | 未开始 |

## 7. 已知问题

| 项 | 现状 |
| --- | --- |
| 视觉观感（大时钟位置、聚焦方框粗细） | 截图已可看布局；实体屏观感仍待人工 |
| 真实实体按键手感 | **NOT RUN**（无人工） |
| 功耗实测 | **NOT RUN**（无电流表）；P3.2 已实机证明 GPIO0 唤醒可行（`P3.2_LOG.md` §13） |
| 自动浅睡策略 | 未开始（P3.2 产品化内容）；手动实验入口仅探针固件包含 |
| 熄屏电流 | 待测，需分别记录背光、面板待机和 CPU 浅睡 |
| 真实断电冷启动恢复 | P2.3 遗留，仍需拔电验证 |

## 8. 下一步

按 [P3.2 分步验收](phase3/P3.2_TEST.md) 补足实体键、长期稳定性与功耗证据，再评估自动浅睡。断电时间可信度必须在提醒调度前解决。

---

# 第二部分　文件清单

> 路径相对 `<PROJECT>`。下表行数为历史快照，当前以源码为准。
> `build/`（约 2,400 个）与 `managed_components/`（约 5,100 个）是生成物/还原依赖，单列说明。

## 2.1 根目录

| 路径 | 行数 | 作用 |
| --- | ---: | --- |
| `CMakeLists.txt` | 4 | ESP-IDF 工程入口 |
| `partitions.csv` | 4 | 三行分区表（nvs / phy_init / factory 7.94 MB） |
| `sdkconfig.defaults` | 57 | 编译默认配置，只追加不改上游项 |
| `dependencies.lock` | — | 托管组件精确版本 |
| `LICENSE` | — | 上游 MIT |
| `UPSTREAM.md` | 71 | 上游基线、复制清单、BSP 差异记录 |
| `.gitignore` / `.gitattributes` | 15 / 5 | 排除生成物；锁定 BSP 行尾 |

## 2.2 `main/`

| 路径 | 行数 | 作用 |
| --- | ---: | --- |
| `CMakeLists.txt` | 24 | 组件源文件与依赖（bsp / nvs_flash / esp_timer） |
| `main.c` | 183 | 启动编排：日志→自检→NVS→I2C→显示→LVGL→电源→时间→导航→输入→维护任务 |
| `ui_theme.h` | 99 | **UI 规范唯一常量源**：几何、颜色、字号、行宽、时钟布局、占位文本 |
| `ui_kit.h/.c` | 123 / 392 | 页面骨架、列表（38 px 行 ×6，尾线不悬空）、**数值聚焦框**、状态栏统一刷新 |
| `ui_clock.h/.c` | 25 / 69 | 锁屏大时钟块（日期/64px 时钟/星期） |
| `ui_page.h` | 26 | 页面契约：`id` + 4 个钩子 |
| `nav.h/.c` | 57 / 215 | 导航：栈、1 Hz 心跳、按键路由、**锁屏/解锁回菜单**、电源事件联动 |
| `nav_core.h/.c` | 37 / 128 | 导航栈纯逻辑 + 启动自检 |
| `page_lock.h/.c` | 6 / 55 | 锁屏：大时钟，任意键短按解锁 |
| `page_menu.h/.c` | 6 / 118 | 菜单：诊断/设置、选中项跨页面恢复 |
| `page_diag.h/.c` | 9 / 165 | 诊断页：电量/堆/按键/次数/丢弃（临时校时探针已在 P2.5 删除） |
| `page_settings.h/.c` | 6 / 313 | 设置：五项列表；亮度/熄屏/时区**就地编辑**，日期时间与关于进子页 |
| `page_set_clock.h/.c` | 6 / 326 | 手动校时：五字段 + 「保存」行，浏览/编辑两级 |
| `page_about.h/.c` | 6 / 123 | 关于：版本/构建/固件/芯片/IDF/LVGL/Flash |
| `app_input.h/.c` | 55 / 163 | 边沿事件（PRESS/CLICK/LONG）、队列、丢弃计数 |
| `app_power.h/.c` | 21 / 59 | CW2017 电量与电压缓存 |
| `app_monitor.h/.c` | 23 / 56 | 堆采样与 `[MEM]` 日志 |
| `svc_time.h/.c` | 93 / 369 | 时区、校时（含字段校时与闰年判定）、格式化、星期、每小时落盘、自检 |
| `svc_config.h/.c` | 41 / 203 | NVS 单入口：5 键 + 版本、夹紧、按需写、失败降级 |
| `svc_power.h/.c` | 77 / 197 | 屏幕状态机：配置驱动的亮度/自动熄屏、暗屏、熄屏、按键放行、预览/提交/恢复 |
| `ui_list_math.h/.c` | 19 / 91 | 列表索引/逐行滚动纯逻辑 + 自检 |
| `ui_font_cjk_14.c` | 生成 | 14 px 中文子集（54 汉字 + ASCII） |
| `ui_font_cjk_20.c` | 生成 | 20 px 中文子集 |
| `ui_font_clock_64.c` | 生成 | 64 px 数字子集 |
| `dbg_console.h/.c`、`dbg_capture.h/.c` | — | 调试命令与抓帧 |
| `dbg_sleep.h/.c` | — | 手动浅睡实验，仅双开关启用 |

## 2.3 `tools/`

| 路径 | 行数 | 作用 |
| --- | ---: | --- |
| `tools/gen_fonts.sh` | 46 | 生成三个字库子集（源字体可替换） |
| `tools/gen_fonts_chars.py` | 43 | 从字符串字面量抽取屏幕用字（跳过注释/日志/`#include`/页面 id），ASCII 取可见全集 |
| `tools/check_glyphs.py` | 102 | 解析 cmap（连续段 + 稀疏段），逐字校验屏幕文案是否有字形 |
| `tools/capture_screen.py` | 约 230 | 收帧、CRC 校验、拼回 240×320、纯 Python 编码 PNG |
| `tools/shoot.py` | 约 210 | 按脚本导航并逐屏截图（每步断言 page/配置） |
| `tools/run_tests.py` | 约 400 | 待机与交互真机回归，断言 + 汇总 + 配置回滚 |
| `tools/soak.py` | 约 80 | 长跑采样（CSV） |
| `tools/sleep_probe.py` | — | 分步串口验收 |
| `tools/check_sleep_builds.py` | — | 正式与实验构建的离线镜像、符号及分区检查 |
| `tools/test_usb_keys.py` | — | 三键短按、长按与恢复时的按压抑制 |
| `tools/test_sleep_probe.py` | — | 离线协议测试 |

## 2.4 `components/bsp/`

| 路径 | 作用 |
| --- | --- |
| `CMakeLists.txt` / `idf_component.yml` | 组件声明与依赖 |
| `include/bsp_pins.h` | **引脚、按键电压窗口、时序常量**；释放延时（`HOLD 120→60`） |
| `include/bsp_display.h` | 面板/背光/LVGL 初始化与锁 |
| `include/bsp_button.h` | 三键驱动与事件回调 |
| `include/bsp_battery.h` / `bsp_audio.h` / `bsp_i2c.h` | 电量计 / 音频（未调用） / 共享 I2C |
| `include/bsp_display_capture.h` | 刷屏截帧钩子（调试版启用） |
| `src/bsp_display.c` / `bsp_display_lvgl.c` | SPI+ST7789 初始化、背光；LVGL 任务与锁 |
| `src/bsp_display_rounding.c/.h` | 30 px 圆角遮罩逐行计算 |
| `src/bsp_display_capture.c` | 截帧状态机 |
| `src/bsp_button.c` | ADC 阶梯解码 + 按键锁 + `iot_button` 适配 |
| `src/bsp_battery.c` / `bsp_i2c.c` | 电量读取 / I2C 总线 |
| `src/bsp_audio.c` / `bsp_es8311_sleep_check.c/.h` | 音频与休眠检查（未调用） |

## 2.5 `patches/`

| 路径 | 作用 |
| --- | --- |
| `patches/bsp/0001-reduce-button-release-hold.patch` | 按键释放判定 120→60 ms |
| `patches/bsp/0002-reversible-display-sleep.patch` | 可逆显示休眠 |
| `patches/bsp/0003-button-probe.patch` | 实验版按键暂停与恢复 |

## 2.6 `docs/`

| 路径 | 作用 |
| --- | --- |
| `PROJECT_STATUS.md` | 本文件：项目现状与全量文件清单 |
| `UI_DESIGN_SPEC.md` | **视觉/交互权威规范**：布局、颜色、字号、键语义、按键时序、安全边距、中文与时钟块 |
| `BLE_REFERENCE.md` | BLE 技术储备（NimBLE、官方分支、Nordic 库） |
| `P1_BUILD_REPORT.md` / `P1_CLOSEOUT.md` / `P1_CODE_GUIDE.md` | P1 构建记录、收尾基线、代码阅读指南 |
| `phase0/00`–`06` | 背景、上游分析、BSP 参考、启动流程、路线图、最小系统、**决策日志 D1–D72** |
| `phase2/00`–`03` | 架构、UI 组件、导航、分阶段计划与验收 |
| `phase2/P2.1_REPORT.md` … `P2.5_REPORT.md` | 各阶段实施报告 |
| `phase2/P2.5_TUNING_LOG.md` | P2.5 之后的交互微调汇总（键语义终表、资源变化、决策 D43–D51） |
| `phase2/P2.6_REPORT.md` | P2.6 实施报告（截帧方案、回归测试、视觉修正、资源） |
| `phase2/P2_CLOSEOUT.md` | **P2.1–P2.6 最终验收汇总**（功能/位置/验证/结果/遗留） |
| `phase2/screenshots/` | 11 张真机截图（来自 ST7789 实际像素，含锁屏） |
| `phase2/soak.csv` | 20 分钟长跑采样 |
| `P3_POWER_PREP.md` | P3 低功耗前置分析（**P3.1 已修订** §2.2 ADC 唤醒判断） |
| `phase3/P3.1_REPORT.md` | P3.1 待机基础报告（STANDBY 时序、心跳解耦、降频、18 项验证） |
| `phase3/P3.2_WAKEUP_PLAN.md` | GPIO0/ADC 可逆唤醒分析（8 问）与实施步骤草案 |
| `phase3/P3.2_LOG.md`、`phase3/P3.2_TEST.md` | 实验记录、构建证据与真机验收步骤 |
| `upstream/**` | 官方文档与技能的中英只读副本（`MANIFEST.md` 记录来源） |

## 2.7 生成物

| 路径 | 规模 | 说明 |
| --- | ---: | --- |
| `build/` | 约 2,400 文件 | 构建产物（镜像、map、分区表），可删可重建 |
| `managed_components/` | 约 5,100 文件 | 由 `dependencies.lock` 还原，不入库 |
| `.git/` | — | 版本库 |

## 2.8 工程之外相关

| 路径 | 作用 |
| --- | --- |
| `<SDK_ROOT>/folotoy-ai-passport` | 上游只读检出（`c1edee11`） |
| `<IDF_PATH>` | 本工程工具链与 IDF |
| `<WORKSPACE>/.agents/skills/ai-passport-build` / `ai-passport-flash` | 编译与刷机流程 |
| `<LOCAL_BACKUP>/` | 原厂全片备份与 cardid 备份 |

---

## 附：常用命令

```bash
# 编译
. <IDF_PATH>/export.ps1
cd <PROJECT>
idf.py build

# 日常烧录（布局未变，只写 app 分区）
idf.py -p COMx app-flash

# 改中文文案后：重生成字库并校验覆盖
bash tools/gen_fonts.sh
python tools/check_glyphs.py
```
