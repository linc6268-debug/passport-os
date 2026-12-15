# 功能矩阵 —— 8 个开源项目 × 现有 PassportOS

> 状态标记：● 源码实现且有真机/发布证据　◐ 源码实现但未见真机证据　○ 仅 README 声称或部分实现　— 无　§ 仅设计借鉴价值
> 我们 = 现有 PassportOS（v0.2.1）。

| 维度 | manchunx7 passport-os | weibaohui appfw | FoloToy mpy | flxos | meta-pass | ranshuo | zh30 Rust | yourtion | **我们** |
| --- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **硬件适配** | ● 完整（同硬件同 IDF） | ● BSP 完整 | ● 官方驱动 | ◐ profile 机制 | ● bootloader/slot | ● MicroPython 驱动 | ◐ 自写 HAL | ◐ bsp 依赖 | ● 完整+P3 实测 |
| **UI 框架** | ● LVGL 主题系统（5 套） | ◐ UI 骨架状态机 | ◐ 基础显示 API | ● 桌面级 UI | ● 菜单启动器 | ○ 简单屏 | ● 自绘 shell | ◐ launcher | ● 黑白 LVGL + 聚焦框 |
| **应用注册** | ● 注册表+ID 持久化 | ● 工具表（MCP） | ○ main.py 单应用 | ● FlxApp 运行时 | § slot=固件级 | ● Python 包推送 | ◐ 编译期 | ◐ 早期 | ○ 仅页面 |
| **应用生命周期** | ● init/start/stop/prepare_stop/on_back | ◐ 框架回调 | ○ | ● | — | ○ | ◐ | ◐ | ● 页面 on_create/destroy/on_back |
| **动态应用安装** | —（仅开关可见性） | — | ● 改 main.py | ○ | ● 动态固件 slot | **● BLE 推 Python 小程序** | — | — | — |
| **按键事件分发** | ● 6 事件+双击 | ◐ | ○ | ● | ● | ● | ● | ◐ | ● PRESS/CLICK/LONG 边沿 |
| **电源管理** | ● 电量告警/关机流程 | ◐ 屏幕休眠 | ○ | ◐ | — | ○ | ○ | — | ● 亮度/暗屏/STANDBY 状态机 |
| **Deep Sleep（关机）** | ● GPIO 唤醒（仅 UP?） | — | ○ | ◐ | — | — | — | — | ● 实测任意键唤醒 |
| **Light Sleep** | — | — | — | ◐ | — | — | — | — | **● 实机闭环（timer+GPIO）** |
| **按键/定时唤醒** | ● deep sleep UP 唤醒+长按确认 | — | — | ◐ | ● slot 切换 | — | — | — | **● 双路径实测** |
| **BLE 连接** | ○ 仅 Muse 配件 | — | ● 基础 API | ● Connectivity 层 | — | **● Web Bluetooth PWA** | — | — | — |
| **手机/PC 配套** | **● Windows Studio（UDP 局域网）** | — | ○ 无 | ◐ Web 模拟器 | ● USB installer | **● 手机 PWA** | — | — | — |
| **中文字体** | ● 分字库+符号表+校验 | ● 双字号字库 | ○ | ○ | ○ | ○ | ○ | ○ | ● 子集+构建期守卫 |
| **音频** | ● ES8311/流媒体/提示音 | **● HLS/ICY 管线** | ◐ 基础 | ○ | — | ○ | — | — | — |
| **提醒调度** | **● 周规则+服务+MCP** | — | ○ | ◐ | — | ○ 小程序级 | — | — | — |
| **配置/应用存储** | ● NVS+SPIFFS 2MB | ● NVS+导入导出 | ● | ◐ | ● slot 表 | ● | ◐ | ◐ | ● NVS（5 键）+写计数 |
| **测试** | **● 50 个测试脚本** | ◐ host mock | ○ | ● CI 双流水线 | ◐ mock 模式 | ● _verify 系列 | ◐ | ○ | ● 18 项回归+截帧+守卫 |
| **内存/Flash 透明度** | ◐ 文档提及 | ● 注释量化（6KB/10KB） | — | ○ | ● 分区图 | — | — | — | **● 全程实测记录** |
| **项目成熟度** | **高**（rc.73，当天推送） | 中 | 中（官方） | 中（AGPL，5 月未更） | 中 | 中低（个人） | 中低 | 低 | 中高（冻结基线） |
| **许可证可复用** | **MIT** | MIT | MIT | **AGPL ⚠** | MIT | MIT | MIT | **无 LICENSE ⚠** | 自有 |

## 关键读法

1. **passport-os 是唯一"产品级全栈"**：应用生态、字体、测试、伴侣、电源、提醒全都有真机证据。
2. **BLE 动态应用只有 ranshuo 打通**（Web Bluetooth 推 Python 小程序）；passport-os 反而没有手机 BLE 互联。
3. **Light Sleep 只有我们做了真机闭环**；passport-os 把 deep sleep 当"关机"用，没有浅睡。
4. **许可雷区**：flxos 是 AGPL，yourtion 无 LICENSE——这两家不可直接复用代码。
5. **测试文化**：passport-os 与我们最重测试；这两个候选质量意识最接近。
