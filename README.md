[![License: MITNC-1.0](https://img.shields.io/badge/License-MITNC--1.0-red.svg)](https://github.com/the-shop/mitnc/blob/main/LICENSE)
[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-5.5.3-red.svg)](https://docs.espressif.com/projects/esp-idf/)
[![LVGL](https://img.shields.io/badge/LVGL-9.5-blue.svg)](https://lvgl.io/)

# PassportOS — FoloToy AI Passport 嵌入式应用开发底座

**为 FoloToy AI Passport（ESP32-C3 + ST7789 240×320）打造的开源固件底座：中文界面、菜单导航、设置、时钟、锁屏与可恢复待机，基于 ESP-IDF 5.5.3 和 LVGL 9.5。**

> An open-source firmware foundation for the FoloToy AI Passport (ESP32-C3, ST7789 240×320): Chinese UI, menu navigation, settings, clock, lock screen and recoverable standby, built on ESP-IDF 5.5.3 + LVGL 9.5.

开机直达菜单，三键操作。给这台小设备一个能继续长出应用的系统层，而不是一次性 Demo。

<p align="center">
  <img src="docs/phase2/screenshots/00_menu.png" width="180" alt="主菜单">
  <img src="docs/phase2/screenshots/02_settings.png" width="180" alt="设置">
  <img src="docs/phase2/screenshots/06_clock_browse.png" width="180" alt="时钟">
  <img src="docs/phase2/screenshots/10_lock.png" width="180" alt="锁屏">
</p>

## ✨ 已实现

- **中文界面**：完整中文字库守卫，菜单逐行滚动、数值聚焦框就地编辑
- **导航栈**：页面骨架 + 列表公共组件，1 Hz 心跳驱动
- **设置系统**：亮度、自动熄屏、时间与时区，配置持久化
- **时钟与锁屏**：长按锁屏，待机后第一按只亮屏、第二按才解锁
- **可恢复待机**：面板休眠 + UI 暂停 + 后台降频，100 轮待机唤醒回归通过
- **硬件服务层**：三键 ADC 阶梯输入（边沿事件模型）、电量、堆监控、背光与电源管理
- **真机验证**：18 项自动化回归 + 真机截帧，启动到就绪约 419 ms

## 🧱 分层架构

| 层 | 内容 |
| --- | --- |
| L1 硬件 | ESP32-C3、ST7789P3、三键 ADC 阶梯、CW2017、ES8311 |
| L2 依赖 | ESP-IDF 5.5.3、LVGL 9.5.0、esp_lvgl_port 2.9.0（版本锁定） |
| L3 BSP | 面板驱动、可逆面板休眠 |
| L4 服务 | 输入边沿事件、导航栈、电量、堆监控、时间、配置、电源/背光 |
| L5 外壳 | 页面骨架、列表、时钟、锁屏、菜单、设置、诊断 |
| L6 应用 | 规划中——SDK v1.0 路线图见 [docs/research](docs/research/SDK_V1_ROADMAP.md) |

## 📈 当前进度

- **P2 已完成**：中文界面、菜单导航、设置、时钟与锁屏，见 [P2 总结](docs/phase2/P2_CLOSEOUT.md)
- **P3.1 已实现**：可恢复待机，见 [待机报告](docs/phase3/P3.1_REPORT.md)
- **P3.2 实验中**：定时与 GPIO0 按键唤醒浅睡已在实验固件验证；自动浅睡策略与功耗测量待完成，见 [实验记录](docs/phase3/P3.2_LOG.md)
- **SDK v1.0 规划阶段**：按模块复用开源实现，见 [路线图](docs/research/SDK_V1_ROADMAP.md) 和 [决策记录](docs/phase0/06_DECISION_LOG.md)
- 完整状态与文件清单见 [项目总结](docs/PROJECT_STATUS.md)

## 🚀 构建与测试

在已激活的 ESP-IDF 5.5.3 环境中，从仓库根目录运行：

```sh
idf.py set-target esp32c3
idf.py build
```

不依赖硬件的协议测试（Python）：

```sh
python -m unittest discover -s tools -p test_sleep_probe.py
```

## ⚠️ 刷写须知

本仓库为脱敏快照。历史报告中的本地路径、串口及设备标识已替换，原工程提交号和标签仅供追溯。刷写前请先核对设备分区并备份原厂数据，避免覆盖设备身份区。

上游来源和补丁见 [UPSTREAM.md](UPSTREAM.md)。

## ⭐ 支持项目

如果你也在玩 FoloToy AI Passport 或 ESP32-C3 小屏设备，欢迎点个 Star、提 Issue 交流。让更多同好能找到这个底座，一起往上长应用。

## 📄 许可

[MITNC-1.0](LICENSE)（非商业使用许可）。

---

**Keywords**: esp32, esp32-c3, esp-idf, lvgl, embedded, firmware, folotoy, ai passport, st7789, chinese ui, 嵌入式, 固件, 开源硬件
