# P1 构建报告

> 日期：2026-12-11
> 基线：FoloToy `ai-passport` @ `c1edee11d69904eb9ff5040f368ad4980f40eeb5`
> 结论：官方基线与本工程均 **构建通过，0 warning**。未烧录，设备项全部未验证。
> P1 收尾的完整验收与资源基线见 `P1_CLOSEOUT.md`。

---

## 1. 工具链

| 项 | 值 |
| --- | --- |
| ESP-IDF | **v5.5.3**（`<IDF_PATH>`，浅克隆 v5.5.3，含全部子模块） |
| Python 环境 | `~\.espressif\python_env\idf5.5_py3.14_env`（独立 venv） |
| 工具根目录 | `~\.espressif\tools`（与 `<IDF_TOOLS_PATH>` 下的 6.1.1 工具链分离） |
| 交叉编译器 | `riscv32-esp-elf esp-14.2.0_20251107` |
| CMake / Ninja | 3.30.2 / 1.12.1 |
| 目标 | esp32c3，8 MB Flash，无 PSRAM |

### 1.1 与既有环境的关系

- 5.5.3 使用 `~/.espressif`（工具 + venv），6.0.1/6.1.1 使用 `<IDF_TOOLS_PATH>`。**两套物理分离**。
- 未修改任何 shell 启动文件、未设置全局环境变量；`export.ps1` 只在单次进程内生效。
- 未删除、覆盖 `<SDK_ROOT>/v6.0.1`、`<SDK_ROOT>/v6.1.1` 或 Muse SDK 检出。

【未验证】6.1.1 环境在本次安装后仍可正常构建 Muse SDK——需要一次实际构建才能确认，
本次未执行（避免与 P1 无关的长时间编译）。

---

## 2. 官方基线构建（未修改源码）

```
cd <SDK_ROOT>/folotoy-ai-passport
idf.py set-target esp32c3      # 首次配置，组件解析 + managed_components 下载
idf.py build
```

| 项 | 结果 |
| --- | --- |
| 退出码 | **0** |
| warning | **0** |
| error | 0 |
| `git status` | 干净（仅 `build/`、`managed_components/`、`sdkconfig`，均在 `.gitignore` 内） |
| App 镜像 | `FoloToy-AI-Passport.bin`，`0x174660` = **1,525,344 B** |
| 分区占用 | app 分区 `0x7F0000`，剩余 `0x67B9A0`（**82% free**） |
| Bootloader | `0x5220` = 21,024 B |
| SHA-256 | `F22892F7666FA0E35598D12E17779D10FF7D1AA0CC5964663498692651847BDA` |

`idf.py size`：

| 段 | 字节 |
| --- | ---: |
| Flash Code (`.text`) | 1,179,064 |
| Flash Data (`.rodata` + `.appdesc`) | 211,472 |
| DRAM 合计 | 154,400（48.06%） |
| Total image | 1,525,236 |

【结论】官方基线与锁定的 `dependencies.lock` 完全自洽，`>=5.5.3,<5.6.0` 约束无冲突。
后续所有"编译失败"都可以归因到本工程，而不是环境或上游。

---

## 3. PassportOS 构建

```
cd <PROJECT>
idf.py set-target esp32c3
idf.py build
idf.py size
```

| 项 | 结果 |
| --- | --- |
| 退出码 | **0**（首次构建，无返工） |
| warning | **0** |
| error | 0 |
| App 镜像 | `PassportOS.bin`，`0xA05A0` = **656,800 B** |
| 分区占用 | app 分区 `0x7F0000`（约 7.94 MB），剩余 `0x74FA60`（**92% free**） |
| Bootloader | `0x5220` = 21,024 B（与官方一致） |
| SHA-256 | `5DDB6A8A001755CEFF421D8769FA35D6C0EF9A9DF1E411091DA2DD32F9C6CB3D`（官方三行表，最终烧录版本） |

`idf.py size`：

| 段 | 字节 | 占比 |
| --- | ---: | ---: |
| Flash Code (`.text`) | 448,368 | — |
| Flash Data (`.rodata` + `.appdesc`) | 134,756 | — |
| DRAM 合计 | 78,596 | 24.46% |
| ├ IRAM (`.text`) | 66,040 | 20.55% |
| ├ `.data` | 7,484 | 2.33% |
| └ `.bss` | 5,072 | 1.58% |
| DRAM 剩余 | 242,700 | — |
| RTC SLOW | 56 | 0.68% |
| Total image | 656,680 | — |

### 3.1 为什么比官方小 57%

【事实】符号表核对（`build/PassportOS.map`）：

| 符号 | 出现次数 |
| --- | ---: |
| `nimble_port_init` | 0 |
| `esp_wifi_init` | 0 |
| `esp_codec_dev_open` | 0 |

即：虽然 `sdkconfig` 保留 `CONFIG_BT_ENABLED=y`，但 P1 代码从未引用 NimBLE / Wi-Fi / 音频
API，链接器（`--gc-sections`）把这些目标文件全部丢弃。**配置开启 ≠ 链接进镜像**。

【结论】P1 的 656 KB 基本由 LVGL + 显示驱动 + 按键 + I2C + 电量 + 本工程代码构成，
是后续加功能时可对照的干净基线。

---

## 4. 依赖清单（实际解析结果）

`dependencies.lock` 与官方逐字节一致，构建未产生锁文件差异。

| 组件 | 版本 | 来源 | 用途 |
| --- | --- | --- | --- |
| `idf` | 5.5.3 | 本地安装 | 框架 |
| `lvgl/lvgl` | 9.5.0 | Component Registry | UI 渲染 |
| `espressif/esp_lvgl_port` | 2.9.0 | Registry | LVGL 任务/显示接入/锁 |
| `espressif/button` | 4.2.0 | Registry | 按键事件判定 |
| `espressif/esp_codec_dev` | 1.6.2 | Registry | ES8311 驱动（P1 未链接） |
| `espressif/cmake_utilities` | 1.1.1 | Registry | `button` 的传递依赖 |

许可证以各组件包内 `LICENSE` 为准（LVGL MIT；Espressif 组件 Apache-2.0）。
`managed_components/` 由 Component Manager 还原，**不入库**。

---

## 5. 配置核对（`sdkconfig` 实际值）

| 项 | 期望 | 实际 |
| --- | --- | --- |
| 目标 | esp32c3 | `CONFIG_IDF_TARGET="esp32c3"` |
| 控制台 | USB Serial/JTAG | `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y` |
| 颜色深度 | 16 | `CONFIG_LV_COLOR_DEPTH=16` |
| LVGL 分配器 | 系统堆 | `CONFIG_LV_USE_CLIB_MALLOC=y` |
| 字号 | 14/20/24 | 三项均 `=y` |
| 主任务栈 | 4096 | `CONFIG_ESP_MAIN_TASK_STACK_SIZE=4096` |
| Trace Facility | 关闭 | `# CONFIG_FREERTOS_USE_TRACE_FACILITY is not set` |
| BLE | 编译开启、未初始化 | `CONFIG_BT_ENABLED=y`（map 中无 NimBLE 符号） |

---

## 6. 产物

| 文件 | 说明 |
| --- | --- |
| `build/PassportOS.bin` | 应用镜像（含 bootloader 偏移信息见 `flash_args`），**未烧录** |
| `build/PassportOS.elf` | 调试符号，与 bin 同次构建 |
| `build/PassportOS.map` | 符号与尺寸来源 |
| `build/bootloader/bootloader.bin` | `0x5220` |
| `build/partition_table/partition-table.bin` | 官方三行分区表生成 |
| `build/flash_args` | 分段烧录地址（未使用） |

【决策】P1 不生成 `merge-bin` 合并镜像。合并镜像会对空隙填充，可能重置 NVS；
是否使用取决于烧录方案（待确认）。

---

## 7. 未验证事项

| # | 项 | 原因 | 验证方式 |
| ---: | --- | --- | --- |
| 1 | 实机启动、屏幕显示、圆角裁切 | 未授权烧录 | 上板观察 |
| 2 | 三键单击/长按、按键锁行为 | 未上板 | 连按 200 次 + 长按，比对 dropped 与 glitch |
| 3 | 电量读数与 `--` 降级 | 未上板 | 插拔 USB、对照万用表 |
| 4 | 运行时 free / largest（80 KB 目标） | 未上板 | 串口 `[MEM]` 日志 |
| 5 | LVGL 任务实际栈/优先级 | 需运行时读取 | `uxTaskGetSystemState` 或 Kconfig |
| 6 | 帧率与刷屏观感 | 未上板 | 目视 + 帧计时 |
| 7 | 6.1.1 / Muse 环境未受影响 | 未构建 | 需要时单独构建验证 |

---

## 8. 复现命令（完整）

```bash
# 1) 激活（Git Bash）
. <SDK_ROOT>/esp-idf-v5.5.3/export.sh
idf.py --version            # 必须 v5.5.3

# 2) 官方基线（只读参考）
cd <SDK_ROOT>/folotoy-ai-passport
idf.py set-target esp32c3 && idf.py build

# 3) 本工程
cd <PROJECT>
idf.py set-target esp32c3 && idf.py build && idf.py size
```

PowerShell 对应 `export.ps1`（本次实际使用）。

【注意】首次构建约 20 分钟（Windows + 杀毒实时扫描），增量构建约 10–30 秒。

---

## 9. 首次烧录与首启验证（2026-12-11）

> **注意**：本节记录的是 D23（保留 cardid、app 3 MB）方案下的首次烧录，**已被 D24 取代**。
> 最终状态见 §10。

### 9.1 烧录前的设备核查

设备原为 Muse 布局（分区表在 `0x10000`，app 在 `0x20000`，`muse-gadget 1.0.5`），
与 PassportOS 的 bootloader/表偏移完全不同，因此**首次必须完整烧录**（bootloader + 分区表 + app）。
详细实测见 `docs/phase0/06_DECISION_LOG.md` §5。

| 项 | 结果 |
| --- | --- |
| 原厂 cardid（`0x356000`） | **已被 Muse 覆盖**，原 64 字节特征在整片中不存在 |
| 原厂身份副本 | 仅存于 `factory-full-flash.bin`，16 KB SHA-256 `[redacted]` |
| 写入范围 | `0x0`、`0x8000`、`0x10000`–`0xB05A0`；cardid 不在其中 |

### 9.2 烧录

```text
idf.py -p COMx flash
  bootloader 0x0       0x5220
  partition 0x8000     3072 B
  app       0x10000    656,800 B
```

退出码 0；app 与分区表两段 `Hash of data verified`。

随后从原厂备份恢复身份区：

```text
esptool write_flash 0x356000 cardid_factory.bin   # 擦除范围 0x356000–0x359FFF
回读 SHA-256 = [redacted]（与备份一致）
```

### 9.3 首启串口摘要

```text
boot: 2 factory  factory app  00 00 00010000 00300000
boot: 3 cardid   WiFi data    01 02 00356000 00004000
app_init: Project name: PassportOS
main: ===== Passport OS P1 =====   idf v5.5.3
bsp_i2c: 发现设备 @0x18 (ES8311) / @0x63 (CW2017)
bsp_disp: 显示就绪 240x320
bsp_lvgl: LVGL 就绪，全局圆角=30
input: 就绪：队列 8 项，任务栈 3072 B，优先级 5
bsp_btn: 按键就绪 ADC1_CH0，短按 180ms 长按 500ms
bsp_batt: CW2017 ready: SOC=100%, voltage=4199–4214 mV
mon: [MEM] free=248.3KB largest=116.0KB min=247.5KB
```

| 指标 | 实测 |
| --- | --- |
| 启动到就绪 | ≈470 ms |
| 启动后 free / largest | 248.3 KB / **116.0 KB**（优于 80 KB 目标） |
| 电量初始化完成后 | 245.4 KB / 112.0 KB |
| 重启 / assert / TWDT | 无（两次复位各观察 7–10 s） |

【未验证】三键实际按下、屏幕观感与圆角、电量变化趋势、长时运行泄漏——需要人工操作与观察。

### 9.4 后续日常烧录

已写入 `.agents/skills/ai-passport-flash/SKILL.md`：
布局不变时默认 `idf.py app-flash`（只写 `0x10000`），保留 NVS；仅布局/bootloader 变化才完整烧录。

---

## 10. 最终基线：官方三行表（D24）

用户恢复原厂备份并把设备当作新机器后，按官方三行表重新构建与烧录。

### 10.1 构建

| 项 | 结果 |
| --- | --- |
| 退出码 / warning | 0 / **0** |
| App 镜像 | `0xA05A0` = 656,800 B |
| app 分区 | `0x7F0000`（7.94 MB），**92% free** |
| SHA-256 | `5DDB6A8A001755CEFF421D8769FA35D6C0EF9A9DF1E411091DA2DD32F9C6CB3D` |
| 分区表 | 与上游 `partitions.csv` 逐字节一致（`diff` 验证） |

### 10.2 烧录

| 段 | 偏移 | 大小 | 校验 |
| --- | ---: | ---: | --- |
| bootloader | `0x0` | 21,024 B | Hash verified |
| partition table | `0x8000` | 3,072 B | Hash verified |
| app | `0x10000` | 656,800 B | Hash verified |

回读：`verify_flash 0x10000` → digest matched；设备分区表前 3072 B 与构建产物 md5 一致
（`7cb6f4cc6683e39710dcbaa4e76bd195`）。

### 10.3 首启

```text
boot:  0 nvs        WiFi data  01 02 00009000 00006000
boot:  1 phy_init   RF data    01 01 0000f000 00001000
boot:  2 factory    factory app 00 00 00010000 007f0000
app_init: Project name: PassportOS
main: ===== Passport OS P1 =====
<470 ms 进入就绪；free=248.3KB largest=116.0KB；SOC=93% 4108mV；无重启/assert>
```

### 10.4 身份区现状

整片擦除后 `cardid`（`0x356000`）已清空，回读全部为 `0xFF`。
擦除前已单独备份：`<LOCAL_BACKUP>/`
（16 KB，SHA-256 `[redacted]`，含恢复命令说明）。
Passport OS 不使用该区域，按新机器处理。

### 10.5 后续日常烧录

布局固定为三行表后，默认 `idf.py -p <PORT> app-flash`（只写 `0x10000`，保留 NVS）。
仅当 `partitions.csv`、bootloader 配置变化或设备无法启动时才完整烧录。
规则见 `.agents/skills/ai-passport-flash/SKILL.md`。

### 10.6 干净化：整片擦除后重刷（2026-12-11 晚）

目标：让 Flash 内容与本地代码严格对应，设备上不残留原厂/Muse 的任何分区数据。

| 步骤 | 结果 |
| --- | --- |
| cardid 单独备份 | `<LOCAL_BACKUP>/`，16 KB，SHA-256 `[redacted]`，与 12-09 全片备份一致 |
| `esptool erase_flash` | 成功，`Chip erase completed successfully in 4.0 seconds` |
| 重刷 | bootloader `0x0` / 表 `0x8000` / app `0x10000`，三段 `Hash of data verified` |
| 回读旧分区区 | `0x310000–0x316000`、`0x356000–0x35A000`、`0x700000–0x701000` **全部 `0xFF`** |
| 分区表回读 | 与 `build/partition_table/partition-table.bin` 逐字节一致 |
| `verify_flash 0x10000` | digest matched |

首启（空 NVS）：分区表三条、`Project name: PassportOS`、468 ms 就绪、
`free=248.3KB / largest=116.0KB`、CW2017 重新写入 profile 并就绪（SOC 94% / 4120 mV），
无重启、无 assert。

【结论】当前 Flash = bootloader + 三行分区表 + P1 应用；其余区域为 `0xFF`，无历史残留。
