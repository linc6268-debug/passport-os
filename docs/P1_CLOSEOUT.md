# P1 收尾：真实验收与资源基线

> 基线：本地 Git `6ce7548`（P1 代码在 `10f621e` 后未变，`6ce7548` 仅改分区与文档）
> 环境：ESP-IDF 5.5.3 / esp32c3 / 8 MB / 无 PSRAM
> 原则：只记录已实际执行并有输出的结果；未上板验证的一律写 NOT RUN。

---

## 1. 结论

| 项 | 结果 |
| --- | --- |
| 干净构建 | **PASS**（退出码 0，0 warning） |
| 官方三行表 | **PASS**（`diff` 与上游一致） |
| 整片擦除 + 完整烧录 | **PASS**（三段 hash 校验，回读 digest matched） |
| 启动到就绪 | **PASS**（468 ms，无重启/assert/TWDT） |
| 三键交互 | **NOT RUN**（需人工按键） |
| 屏幕观感 / 圆角裁切 | **NOT RUN**（需目视） |
| 电量变化趋势 | **NOT RUN**（需放电观察） |
| 长时运行泄漏 | **NOT RUN**（需 ≥1 h 观察） |

---

## 2. 源码规模（实测）

| 范围 | 文件 | 行数 |
| --- | ---: | ---: |
| `main/`（5 × `.c` + 5 × `.h` + `CMakeLists.txt`） | 11 | 824 |
| `components/bsp/`（9 × `.c` + 9 × `.h` + CMake/manifest） | 20 | 2,144 |
| 合计 | 31 | 2,968 |

【事实】`main` 的 5 个 C 文件：`main.c`、`app_input.c`、`app_ui.c`、`app_power.c`、`app_monitor.c`；
5 个头文件：对应 `.h` + `ui_theme.h`。

---

## 3. 实际启动调用关系

```
app_main                                    main.c
├─ esp_get_idf_version / reset_reason / wake_cause
├─ bsp_i2c_init                             I2C0, SDA=10, SCL=7
├─ bsp_i2c_scan                             0x08–0x77（实测 0x18、0x63）
├─ bsp_display_init                         SPI2 80MHz + ST7789P3 + LEDC 背光
├─ bsp_lvgl_init                            lvgl_port_init + 240×40 单缓冲 + 圆角遮罩
├─ bsp_display_backlight(100)
├─ app_ui_create                            状态栏 + 5 行列表 + 提示栏
├─ refresh_status_rows                      占位值，先出首帧
├─ app_input_init(on_input)                 队列 8 + 任务 3072/prio5
├─ bsp_button_init(app_input_bsp_callback)  ADC1 + 校准 + 3 个 iot_button
├─ app_input_set_ready(true)
└─ xTaskCreate(app_maint, 3072, prio 3)
      └─ 延迟 2 s → bsp_battery_init（最长 5 s）→ 每 10 s poll + 堆采样
```

【事实】启动时间线（串口实测）：

| 时刻 | 事件 |
| ---: | --- |
| 0 ms | 一级/二级 bootloader，读三行分区表 |
| 155 ms | `app_main` 进入 |
| 303 ms | 显示就绪（SPI + 面板序列 + 背光） |
| 333 ms | LVGL 任务启动 |
| 468 ms | 输入就绪、首帧完成、`就绪` 日志 |
| 2,470 ms | CW2017 检测到（`VERSION=0x0F`） |
| 2,609 ms | SOC/电压就绪（94% / 4120 mV） |

---

## 4. 公共接口现状

| 模块 | 接口 | 调用方 |
| --- | --- | --- |
| `app_ui` | `create / move_selection / set_status_battery / set_row_value / selection` | `main.c`、输入回调 |
| `app_input` | `init / set_ready / dropped / key_name / ev_name / bsp_callback` | `main.c` |
| `app_power` | `init / poll / soc / mv` | `main.c`（维护任务） |
| `app_monitor` | `sample / is_low / log` | `main.c` |
| `bsp_*` | 6 个公开头文件（见 `02_BSP_REFERENCE.md`） | `main` 与 `app_*` |

【事实】`main` 代码没有直接调用 `gpio_*`/`i2c_*`/`i2s_*`/`esp_lcd_*`/`ledc_*`。
`bsp_audio_*` 在 P1 中无任何调用者。

---

## 5. 任务与资源占用

### 5.1 FreeRTOS 任务

| 任务 | 栈 | 优先级 | 归属 | 状态 |
| --- | ---: | ---: | --- | --- |
| `main_task` | 4,096 | IDF 默认 | IDF | `app_main` 返回后删除 |
| `app_input` | 3,072 | 5 | `app_input.c` | 常驻，阻塞收队列 |
| `app_maint` | 3,072 | 3 | `main.c` | 常驻，10 s 周期 |
| LVGL | 7,168 | 4 | `esp_lvgl_port` 默认 | 常驻，5 ms 周期 |
| `esp_timer` | 3,584 | IDF 默认 | IDF | 常驻，按键回调在此 |
| FreeRTOS Timer | 2,048 | 1 | FreeRTOS | 已启用，P1 未创建软件定时器 |

【待验证】`esp_timer` 与 `main_task` 的实际优先级未在本工程覆盖，需
`uxTaskGetSystemState()` 读取；LVGL 任务栈使用峰值也未测。

### 5.2 静态占用（`idf.py size`）

| 段 | 字节 | 说明 |
| --- | ---: | --- |
| Flash Code (`.text`) | 448,368 | 代码 |
| Flash Data (`.rodata`+`.appdesc`) | 134,756 | 只读数据（含字体、字库表） |
| DRAM 合计 | 78,596（24.46%） | 余 242,700 |
| ├ IRAM | 66,040 | 中断/快速路径代码 |
| ├ `.data` | 7,484 | 已初始化数据 |
| └ `.bss` | 5,072 | 零初始化数据 |
| RTC SLOW | 56 | — |
| 镜像 | 656,800 | app 分区 7.94 MB，余 92% |

### 5.3 运行时 Heap（串口实测）

| 时刻 | free | largest | min |
| --- | ---: | ---: | ---: |
| 首帧完成（468 ms） | 248.3 KB | **116.0 KB** | 247.5 KB |
| 电量初始化后（2.6 s） | 245.4 KB | 112.0 KB | 240.7 KB |

启动时 IDF 报告可用堆：178 KiB + 113 KiB + 10 KiB + 7 KiB（分段）。
80 KB 目标已满足；但这是**启动态**，不是长时间运行后的稳态。

---

## 6. 未完成的真机验收

| # | 项目 | 方法 | 当前状态 |
| ---: | --- | --- | --- |
| 1 | UP/DOWN 移动选中行 | 按键后看反白位置 | NOT RUN |
| 2 | OK 单击计数递增、`LAST KEY` 更新 | 连按 20 次 | NOT RUN |
| 3 | 长按是否被识别为 LONG、是否误触相邻键 | 每键长按 10 次，看 `glitch` 增长 | NOT RUN |
| 4 | 黑底白字、四角无裁切、选中行反白 | 目视 + 拍照 | NOT RUN |
| 5 | 电量随放电下降、拔电显示 `--` | 放电 30 min | NOT RUN |
| 6 | 60 min 内 free/largest 不单调下降 | 记 10 s 日志 | NOT RUN |
| 7 | 三键实测电压（重标 `BSP_BTN_MV_TABLE`） | 需临时打印或官方 Button 页 | NOT RUN |
| 8 | 帧率与刷屏观感 | 目视 | NOT RUN |

【说明】第 7 项 P1 无实时电压界面；如需重标，应临时加日志或在 P2 的诊断页保留该功能。

---

## 7. 与文档的差异更正

| 文档 | 原说法 | 实际 |
| --- | --- | --- |
| `05` Rev.2 §6 | 维护任务 10 s | 一致 |
| `P1_BUILD_REPORT` §3 | 分区 3 MB（D23 时期） | 已改回 7.94 MB（§10 为准） |
| 早期计划 | `app_ui` 为硬件验证页 | 实现一致；P2 将把它降级为诊断页 |
