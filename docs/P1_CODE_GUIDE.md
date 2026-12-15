# P1 代码阅读指南与启动调用关系

> 适用版本：PassportOS P1（2026-12-11）
> 目的：让人（而不是 AI）能在 30 分钟内读懂 P1 的全部代码，并知道下一步该改哪里。
> 规模：5 个 C 文件 + 5 个头文件，约 700 行。

---

## 1. 先读什么（推荐顺序）

| 顺序 | 文件 | 读它要回答的问题 |
| ---: | --- | --- |
| 1 | `main/ui_theme.h` | 屏幕怎么分区？颜色和字号有哪些？为什么是这些数值？ |
| 2 | `main/main.c` | 系统按什么顺序启动？哪一步失败会怎样？ |
| 3 | `main/app_input.h/.c` | 按键怎么变成事件？为什么不在回调里做事？ |
| 4 | `main/app_ui.h/.c` | 一页界面怎么搭出来？为什么所有函数内部加锁？ |
| 5 | `main/app_power.h/.c` | 电量多久读一次？失败了显示什么？ |
| 6 | `main/app_monitor.h/.c` | 堆怎么测？什么算"低内存"？ |
| 7 | `components/bsp/include/bsp_pins.h` | 引脚、时序、电压窗口的权威来源（不用改） |

不建议一上来读 `components/bsp/src/**`（1765 行）。BSP 是上游资产，只需按头文件调用；
出问题时再带着具体症状去查对应 `.c`。

---

## 2. 启动调用关系（实际函数）

```
app_main                                    main.c
├─ esp_get_idf_version / esp_reset_reason / esp_sleep_get_wakeup_cause
├─ bsp_i2c_init                            bsp_i2c.c
│    └─ i2c_new_master_bus(I2C0, SDA=10, SCL=7)
├─ bsp_i2c_scan                            bsp_i2c.c
│    └─ i2c_master_probe × 0x08..0x77
├─ bsp_display_init                        bsp_display.c
│    ├─ spi_bus_initialize(SPI2, MOSI=9, SCLK=8, DMA_AUTO)
│    ├─ esp_lcd_new_panel_io_spi(CS=1, DC=20, 80MHz, mode0)
│    ├─ esp_lcd_new_panel_st7789(RST=-1)
│    ├─ panel_reset / panel_init / tx_param ×13（厂商序列）
│    ├─ invert_color(1) / mirror(0,0) / set_gap(0,0) / disp_on
│    └─ backlight_init(LEDC timer0/ch0, 5kHz, 10bit, GPIO21)
├─ bsp_lvgl_init                           bsp_display_lvgl.c
│    ├─ lvgl_port_init（创建 LVGL 渲染任务）
│    └─ lvgl_port_add_disp（240x40 单缓冲, swap_bytes, 圆角遮罩回调）
├─ bsp_display_backlight(100)
├─ app_ui_create                           app_ui.c
│    ├─ 状态栏（标题 + 电量）
│    ├─ 5 × build_row（圆点 + 名称 + 值）
│    ├─ 2 × create_divider（状态栏下、提示栏上）
│    ├─ 提示栏（UP/DOWN: MOVE | OK: MARK）
│    └─ lv_screen_load
├─ refresh_status_rows                     main.c
│    （app_power_soc/mv 尚未初始化 → 显示 --；app_monitor_sample + log）
├─ app_input_init(on_input)                app_input.c
│    ├─ xQueueCreate(8)
│    └─ xTaskCreate(app_input, 3072, prio 5)
├─ bsp_button_init(app_input_bsp_callback) bsp_button.c
│    ├─ adc_oneshot_new_unit(ADC1) + config(CH0, 12dB) + cali
│    └─ ×3 iot_button_create + 5 个事件回调
├─ app_input_set_ready(true)
└─ xTaskCreate(app_maint, 3072, prio 3)    main.c
```

【关键】`app_ui_create()` 在 `bsp_button_init()` 之前，`set_ready(true)` 在两者都成功之后。
这样任何按键事件都不可能早于 UI 存在。

---

## 3. 运行时数据流

### 3.1 按键 → 屏幕

```
GPIO0 电压
  └─ iot_button 轮询（esp_timer 任务）
      └─ button_level()                    bsp_button.c
          ├─ 1 ms 内复用一次平均采样
          ├─ adc_cali_raw_to_voltage
          ├─ window_of(mv)  → 0/1/2 或 -1
          └─ decoder_feed(40ms 确认 / 120ms 保持)
      └─ 事件：PRESS / CLICK / DOUBLE / LONG / RELEASE
          └─ on_bsp_key()                  app_input.c
              ├─ 只保留 CLICK、LONG
              └─ xQueueSend(0)  ──失败→ ++s_dropped
                  └─ input_task（prio 5）
                      ├─ ready? 否→丢弃
                      ├─ ++s_seq
                      └─ on_input(key, ev, seq, dropped)   main.c
                          ├─ UP/DOWN → app_ui_move_selection(±1)
                          ├─ OK      → ++s_ok_count → 更新 OK COUNT 行
                          ├─ 更新 LAST KEY / DROPPED 行
                          └─ ESP_LOGI("key=...")
```

### 3.2 电量与堆 → 屏幕

```
app_maint（prio 3）
  ├─ vTaskDelay(2 s)                     让首帧先出现
  ├─ app_power_init → bsp_battery_init    最长 5 s（CW2017 就绪等待）
  └─ 每 10 s:
      ├─ app_power_poll → bsp_battery_soc/mv（2 笔 I2C，100 kHz）
      ├─ refresh_status_rows
      │   ├─ 状态栏电量 "82%" / "--"
      │   ├─ BATTERY 行 "82%  3980mV"
      │   ├─ HEAP 行 "118K / 98K"（低内存加 "! "）
      │   └─ app_monitor_log → [MEM] free/largest/min
      └─ vTaskDelay(10 s)
```

### 3.3 线程与锁

| 上下文 | 允许做什么 | 禁止做什么 |
| --- | --- | --- |
| `esp_timer` 任务（按键回调） | 过滤、入队、计数 | 任何 LVGL、任何阻塞调用 |
| `app_input` 任务 | 调 `app_ui_*`、打日志 | 长时间持锁、I2C/音频 |
| `app_maint` 任务 | `bsp_battery_*`、`app_monitor_*`、`app_ui_*` | 触碰按键队列 |
| LVGL 渲染任务 | `lv_timer` 回调、flush | 被其他任务直接调用 `lv_*` |
| `app_main` | 初始化编排 | 进入死循环 |

所有跨任务 UI 更新都经 `app_ui_*`，内部 `bsp_lvgl_lock(200)`；拿不到锁就放弃本次更新。

---

## 4. 每个文件改什么、不改什么

| 文件 | 该改 | 不该改 |
| --- | --- | --- |
| `ui_theme.h` | 视觉参数（行高、边距、字号、颜色） | 不要在这里放业务逻辑 |
| `main.c` | 初始化顺序、维护周期、事件到动作的映射 | 不要直接操作 `lv_*` |
| `app_input.c` | 队列长度、事件过滤规则 | 不要在回调里加阻塞逻辑 |
| `app_ui.c` | 页面结构、行内容 | 不要绕过 `ui_theme.h` 写字面量 |
| `app_power.c` | 轮询策略、日志格式 | 不要直接调 I2C |
| `app_monitor.c` | 阈值、打印格式 | 不要引入 Trace Facility 依赖 |
| `components/bsp/**` | **不改** | 任何修改走 `patches/` 并登记 `UPSTREAM.md` |

---

## 5. 常见改动怎么做

### 5.1 增加一行状态

1. `app_ui.h` 的 `ui_row_id_t` 加枚举（放在 `UI_ROW_DROPPED` 之后）。
2. `app_ui.c` 的 `TAG_ROW_NAME[]` 加对应名称。
3. 若超过 5 行，需要同时改 `UI_ROWS_VISIBLE`（会触发 `#error` 检查，按提示调 `UI_ROW_H`）。
4. 调用方加一次 `app_ui_set_row_value()`。

【注意】`ui_row_id_t` 与 `TAG_ROW_NAME` 顺序必须一致，编译器不会替你检查字符串数组长度；
`build_row()` 用 `index` 直接索引，越界会在运行期读到野指针。

### 5.2 调整行高/字号

只改 `ui_theme.h`。改完必须重新确认：5 行 × (行高+1) ≤ 246，否则编译期 `#error` 会拦住。
字号受 `sdkconfig.defaults` 的 `CONFIG_LV_FONT_MONTSERRAT_xx` 限制，新增字号要同步加配置。

### 5.3 加中文字符串（P2 再做）

P1 的 Montserrat 不含 CJK 字形，直接写中文会显示方框。正确顺序是：
生成 Noto Sans SC 子集 → 注册 `lv_font_t` → 把 `ui_theme.h` 的三个字体宏指向它 →
真机逐字核对。详见 `docs/UI_DESIGN_SPEC.md` §4.1。

---

## 6. 调试入口

| 现象 | 先看 |
| --- | --- |
| 黑屏但背光亮 | `bsp_display_init` 日志、`bsp_pins.h` 引脚、厂商序列 |
| 颜色异常/负片 | `BSP_LCD_INVERT_COLOR`、`swap_bytes`（一次只改一个） |
| 按键无反应 | `bsp_i2c_scan` 无关；看 `bsp_button_init` 返回、`bsp_button_read_mv()` |
| 按键每次差一个 | `BSP_BTN_MV_TABLE` 窗口；用官方 Button 页或临时打印实测 |
| 电量 `--` | `bsp_i2c_scan` 是否有 0x63；CW2017 是否 500 mAh 电芯 |
| 屏冻住 | `[MEM]` 的 largest 是否 < 32 KB；LVGL 分配失败会断言死循环 |
| 频繁重启 | `reset=` 日志；PANIC 看 `idf.py monitor` 回溯 + `build/PassportOS.elf` |

---

## 7. 与官方 demo 的对应关系

| 官方 demo | P1 的替代物 | 差异 |
| --- | --- | --- |
| `demo_display.c` | 不实现 | P1 不验证色块/背光档位 |
| `demo_button.c` | `app_input` + LAST KEY 行 | 不显示实时 mV（需另做标定页） |
| `demo_battery.c` | `app_power` + BATTERY 行 | 轮询由 1 s 改为 10 s |
| `ui_pixel.c` | `app_ui` + `ui_theme.h` | 黑底白字，弃用像素风外壳 |
| `demo_navigation.c` | 无 | P1 只有一页，无导航 |
| `key_guard.h` | 无 | P1 不做 deep sleep，故不需要唤醒键守卫 |
| `demo_low_power.c` | 无 | P1 不做休眠 |
