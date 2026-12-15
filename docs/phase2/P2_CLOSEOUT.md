# P2 系统外壳 —— 最终验收（P2.1 – P2.6 汇总）

> 冻结版本：`v0.1.0`（正式固件不含任何测试代码）
> 验证方式分四类：**Host**（电脑端逻辑）、**Device**（真机自动化）、**Sim**（模拟按键）、
> **Manual**（人工按键 / 目视）。模拟输入通过 ≠ 实体按键通过。

---

## 1. 分阶段成果

| 阶段 | 提交 | 交付 | 验证 |
| --- | --- | --- | --- |
| P2.1 | `b961ca3` | `ui_frame` + `ui_list` 公共组件、`ui_list_math` | Device + Manual |
| P2.2 | `c0bb12e` | 导航栈、1 Hz 心跳、菜单↔诊断 | Device |
| 输入修正 | `0be91ed` | 按下/松开边沿模型（方向键 40 ms、OK 65 ms） | Device + Manual |
| P2.3 | `a7a1ae4` | 时间服务（IDF 时基）、配置 NVS、状态栏时间 | Device |
| P2.4 | `6a76428` | 桌面、锁屏、中文字库、背光管理 | Device + Manual |
| P2.5 | `5569e8b` | 设置（就地编辑/校时/关于）、字库守卫 | Device + Manual |
| 微调 | `4543dc6` | 两级校时、聚焦方框、首尾循环、任意键解锁 | Device |
| P2.6 | 本次 | 真机截帧、回归测试、视觉修正、稳定冻结 | Device + 截图 |

---

## 2. 功能清单

| 功能 | 实现位置 | 验证方法 | 结果 | 遗留 |
| --- | --- | --- | --- | --- |
| 启动直达菜单（根页） | `main.c` / `page_menu.c` | Device（`启动落到菜单`） | PASS（v0.1.1） | — |
| 锁屏大时钟 / 日期 / 星期 | `ui_clock.c` + `ui_theme.h` | 截图 `10_lock` | PASS | 视觉偏好待人工 |
| 状态栏（时间/电量） | `ui_kit.c` `ui_kit_refresh_status` | 截图 `01/03/09` | PASS | — |
| 未校时占位 `--:--` | `svc_time` + 页面 | Device（P2.3 日志） | PASS | 需断电场景复测 |
| 主菜单 / 焦点恢复 | `page_menu.c` | Device（`菜单焦点恢复`） | PASS | — |
| 诊断页 | `page_diag.c` | 截图 `02_diag` | PASS | — |
| 设置：就地编辑 | `page_settings.c` | Device（确认/取消/同值不写） | PASS | — |
| 设置：亮度预览 | `svc_power` preview/commit/restore | Device + 截图 `04` | PASS | — |
| 设置：自动熄屏档位 | `svc_power` + 设置页 | Device（含 15 s 实测熄屏） | PASS | — |
| 设置：时区（15 min 步长） | `svc_time` + 设置页 | Device（P2.5 用例 + 本轮步长） | PASS | 四分之一时区仅逻辑验证 |
| 校时：浏览/编辑两级 + 保存行 | `page_set_clock.c` | Device + 截图 `07/08` | PASS | 「保存」行首屏不可见（待定） |
| 关于：版本/构建/芯片/IDF/LVGL/Flash | `page_about.c` | 截图 `09/10` | PASS | — |
| 锁屏：UP 长按锁屏、任意键解锁回菜单 | `nav.c` | Device（锁屏/解锁/长按无动作） | PASS | 手感 Manual NOT RUN |
| 根页 = 菜单，`OK 长按` 无动作 | `page_menu.c` / `nav.c` | Device（`菜单进入设置并返回`） | PASS（v0.1.1） | — |
| 熄屏：第一下只亮屏 | `svc_power_filter_input` | Device（`自动熄屏/第一下仅唤醒`） | PASS | 手感 NOT RUN |
| 暗屏：点亮即执行 | 同上 | Device（编辑中暗屏用例） | PASS | — |
| 列表首尾循环 | `ui_list_move` | Device（`列表首尾循环`） | PASS | — |
| 数值聚焦方框 | `ui_list_set_value_focus` | 截图 `04/06/08` | PASS | 观感 Manual NOT RUN |
| 中文字库子集 + 构建守卫 | `tools/gen_fonts.sh` / `check_glyphs.py` | 构建期 PASS（187 码位） | PASS | 动态中文未覆盖 |
| 真机截帧 | `dbg_capture` + `tools/capture_screen.py` | 11 张截图 | PASS | 仅调试构建 |
| 回归测试 | `tools/run_tests.py` | 15 项 | PASS | 无实体按键用例 |
| 100 轮往返/锁屏 | 同上 | Device | PASS（堆零漂移） | — |
| 45 分钟长跑 | `tools/soak.py` | Device | 见 P2.6 报告 §7 | 更长时间 NOT RUN |
| 功耗实测 | — | — | **NOT RUN** | 无电流表 |

---

## 3. 自动化 vs 人工

| 类别 | 覆盖 | 说明 |
| --- | --- | --- |
| Host 逻辑测试 | 无独立用例 | 本机无主机 C 编译器；纯逻辑改由**目标机启动自检**覆盖（`ui_list_math` / `nav_core` / `svc_time`） |
| Device 自动化 | 15 项 + 100 轮×2 + 长跑 | `tools/run_tests.py`、`tools/soak.py` |
| 模拟输入 | 覆盖全部 Device 用例 | 走真实 `nav_handle_key`，但**不经过 BSP ADC** |
| 人工按键 | **NOT RUN** | 三键手感、长按阈值、锁屏两段节奏 |
| 人工目视 | 部分 | 截图可看布局；实体屏观感（亮度、可视角度、圆角）仍 NOT RUN |

---

## 4. 冻结范围（v0.1.0 的公共接口）

稳定、后续应用可直接依赖：

| 接口 | 稳定度 | 说明 |
| --- | --- | --- |
| `nav_push/pop/replace/lock/unlock/current/depth` | **稳定** | 页面只通过这些跳转；根页 = 菜单 |
| `ui_page_t`（含 `on_back`） | **稳定** | 新增页面照此实现 |
| `ui_frame_*` / `ui_list_*` / `ui_kit_*` | **稳定** | 布局与列表的唯一实现，含聚焦方框 |
| `ui_clock_*` | 稳定 | 桌面/锁屏共用的时钟块 |
| `svc_time_*` | 稳定 | 日历/单调/时区/校时 |
| `svc_config_*` | 稳定 | 唯一配置入口（`k0..k4` + 版本） |
| `svc_power_*` | 稳定 | 屏幕状态机 + 预览/提交/恢复 |
| `app_input_*` | 稳定 | 边沿事件 + 队列 |
| `bsp_*` | **只读** | 上游资产，唯一偏离是按键 `HOLD 120→60` |

不稳定的部分（明确不承诺兼容）：`page_*` 的具体布局、`dbg_*`（调试构建专用）、
`app_monitor` 的日志格式。

---

## 5. 未决与交接

1. 校时页「保存」行首屏不可见（三种方案待选，见 P2.6 报告 §3.3）。
0. ~~桌面与锁屏无法区分~~ → v0.1.1 已取消桌面层（§8）。
2. 方向键长按会先移动一格（现有语义的必然结果，待确认是否接受）。
3. 彻底断电后的时间可信度：目前靠"每小时落盘 + 启动先信 live"，未标记为不可信。
4. 功耗实测：需要 USB 电流表；固件侧无需改动即可补测。
5. 动态中文（Todo/通知）需要额外字形子集，方案在 `UI_DESIGN_SPEC` §14。
