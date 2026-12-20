[![License: MITNC-1.0](https://img.shields.io/badge/License-MITNC--1.0-red.svg)](https://github.com/the-shop/mitnc/blob/main/LICENSE)

# PassportOS

面向 FoloToy AI Passport（ESP32-C3）的嵌入式应用开发底座，基于 ESP-IDF 5.5.3 和 LVGL。

## 当前进度 · 2026-12-15

- P2 已完成中文界面、菜单导航、设置、时钟与锁屏，见 [P2 总结](docs/phase2/P2_CLOSEOUT.md)。
- P3.1 已实现可恢复待机，见 [待机报告](docs/phase3/P3.1_REPORT.md)。
- P3.2 已在实验固件上验证定时和 GPIO0 按键唤醒浅睡。自动浅睡策略与功耗测量仍待完成，见 [实验记录](docs/phase3/P3.2_LOG.md)。
- SDK v1.0 处于规划阶段。后续沿用现有底座，按模块复用开源实现，见 [路线图](docs/research/SDK_V1_ROADMAP.md) 和 [决策记录 D73–D77](docs/phase0/06_DECISION_LOG.md)。

## 构建与测试

在已激活的 ESP-IDF 5.5.3 环境中，从仓库根目录运行以下命令。

```sh
idf.py set-target esp32c3
idf.py build
```

使用 Python 运行不依赖硬件的协议测试。

```sh
python -m unittest discover -s tools -p test_sleep_probe.py
```

本仓库为脱敏快照。历史报告中的本地路径、串口及设备标识已替换，原工程提交号和标签仅供追溯。刷写前请先核对设备分区并备份原厂数据，避免覆盖设备身份区。

上游来源和补丁见 [UPSTREAM.md](UPSTREAM.md)，许可见 [LICENSE](LICENSE)。
