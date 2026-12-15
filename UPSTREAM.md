# 上游记录（UPSTREAM）

本文件记录 Passport OS 与其上游 FoloToy AI Passport 的关系、同步规则与已知差异。
任何 BSP 升级、补丁落地都必须先更新本文件。

## 来源

| 项 | 值 |
| --- | --- |
| 上游仓库 | `https://github.com/FoloToy/ai-passport` |
| 镜像（备用） | `https://gitee.com/FoloToy/ai-passport` |
| 选定基线 | `c1edee11d69904eb9ff5040f368ad4980f40eeb5`（`main`，2026-11-26） |
| 基线提交数 | 302 |
| 本地只读检出 | `<SDK_ROOT>/folotoy-ai-passport` |
| 许可证 | MIT，Copyright (c) 2026 FoloToy（见 `LICENSE`） |

## 从上游复制的文件

| 本仓库路径 | 上游路径 | 是否修改 |
| --- | --- | --- |
| `components/bsp/**` | `components/bsp/**` | 释放延时、显示休眠、调试按键交接，见补丁 0001–0003 |
| `partitions.csv` | `partitions.csv` | 否 |
| `dependencies.lock` | `dependencies.lock` | 否 |
| `LICENSE` | `LICENSE` | 否 |
| `sdkconfig.defaults` | `sdkconfig.defaults` | **是**：新增 3 项（见文件末尾"Passport OS 追加项"） |
| `docs/upstream/**` | `AGENTS*.md`、`skills/**`、`docs/development/**`、`docs/hardware-design/**` | 否（只读副本） |

## 未复制的上游内容及原因

| 上游内容 | 原因 |
| --- | --- |
| `main/**`（7 个 demo 页面、`ui_pixel`、`demo_navigation`、`demo_radio`） | 属于硬件测试基线 UI，官方明确要求二次开发重新设计；Passport OS 自写 `main/` |
| `tools/**`、`.github/workflows/**` | 面向上游投稿的仓库门禁与发布流程，不适用于本工程 |
| `tests/**` | 与上游接口绑定；本项目按相同方法（桩编译）另建测试 |
| `docs/reference/**`、`docs/contribution/**`、`docs/brand/**` | 社区档案与投稿规范，与开发无关 |

## 修改政策

1. `components/bsp/**` **只读**。需要修改时，在 `patches/bsp/` 生成 `git format-patch` 补丁，
   并在本文件"BSP 差异记录"登记：原因、影响接口、上游是否已修复。
2. `sdkconfig.defaults` 只允许追加，不允许删除或改写上游条目；新增项必须写明依据。
3. `partitions.csv` 在 P1–P4 保持不变。任何分区改动须同步更新烧录说明并重新验证
   （官方 `tools/verify_firmware.py` 的校验逻辑可作参考，但不直接引入）。
4. 上游升级流程：
   - 在只读检出中 `git fetch` 并检出新 commit；
   - 先在该检出跑一次官方 `./tools/validate.sh --firmware`，确认上游自身可编译；
   - 用新版本整体替换 `components/bsp/`，逐字节 `diff` 确认无本地改动；
   - 在本工程 `idf.py build` + 上板回归（屏幕/按键/电量三项）；
   - 更新本文件的基线 commit 与日期。

## BSP 差异记录

| 日期 | 差异 | 原因 | 上游状态 |
| --- | --- | --- | --- |
| 2026-12-11 | 无 | 首次引入，逐字节复制 | — |
| 2026-12-12 | `bsp_pins.h`：仅 `BSP_BTN_HOLD_MS` 120→60（`BSP_BTN_SHORT_PRESS_MS` 最终保持上游 180） | 松开事件晚 120ms 是单击延迟的主因之一。PassportOS 的 `app_input` 不用组件的 CLICK，改用 PRESS/LONG/RELEASE 边沿自组单击（见 `main/app_input.h`），因此 SHORT_PRESS 不再影响手感。实测：改前松开→CLICK 185ms，改后 65ms | 未见上游修复 |

## 已知上游文档漂移（复制时确认，供后续排障）

| 项 | 文档说法 | 源码实际 |
| --- | --- | --- |
| LVGL 缓冲 | 240×20，约 9.6 KB | `BSP_LVGL_DRAW_BUFFER_LINES 40` → 19200 B |
| LVGL 内存池 | 内部 24 KB | `CONFIG_LV_USE_CLIB_MALLOC=y`，走系统堆 |
| factory 分区 | 历史 CHANGELOG 称 3 MB | 现为 `0x7F0000`，无 test 分区 |
| Gitee 镜像 | — | 落后 26 个提交，缺按键锁与截帧钩子 |

## 与 Muse Gadget SDK 的关系

工作区另有 `facebookincubator/muse-gadget-sdk`（ESP-IDF 6.1.1，含 `ai_passport` 板型）。
它与本上游是**两条不同技术路线**，Passport OS 不依赖、不混用其源码；仅在 BLE 安全链路设计上
作为参考（见 `docs/BLE_REFERENCE.md`）。

---

## P2.6（2026-12-12）—— 无新增上游差异

- 截帧完全复用官方 `bsp_display_capture` 钩子（上游 `716080d` 引入），**未修改 BSP**；
- 调试通道与截图工具都在 `main/dbg_*` 与 `tools/`，属自研层；
- P2.6 当时的上游差异为：
  `patches/bsp/0001-reduce-button-release-hold.patch`（`BSP_BTN_HOLD_MS` 120→60）。

## P3.1（2026-12-12）—— 新增可逆显示休眠薄封装

- 新增第二条差异：`patches/bsp/0002-reversible-display-sleep.patch`。
- 内容：`bsp_display_sleep(bool)`（`bsp_display.h/.c` 约 40 行）——
  薄封装 `esp_lcd_panel_disp_sleep()`，加静态幂等位；**不关背光 PWM、不置引脚安全电平**，
  与终止式的 `bsp_display_prepare_deep_sleep()` 刻意区分。
- 为什么必须新增：上游只有终止式接口（调用后必须深睡或重启），
  P3.1 的"熄屏待机"需要可逆的 SLPIN/SLPOUT。
- 可撤销：`git apply -R patches/bsp/0002-reversible-display-sleep.patch`。

## P3.2 实验（2026-12-12）

- 第三条差异见 `patches/bsp/0003-button-probe.patch`，相对 c5dc26f 生成。涉及组件 CMake、bsp_button.h 与 bsp_button.c。仅 PASSPORT_SLEEP_PROBE 开启时编入。
- 本地上游副本没有配对的可逆接口。实验增加 begin/end/ready，端口切换时保留 ADC1 句柄，恢复后等待稳定松开。当前 button 组件定时器只供三键使用。引入其他按键或升级组件前重新核实。
- 正常构建关闭实验选项即可。若撤销 BSP 补丁，先关闭实验选项，再核对逆向补丁。未查询远端是否已有新实现。
