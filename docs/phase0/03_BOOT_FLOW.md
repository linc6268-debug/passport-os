# 03 启动流程、调用关系与任务结构

> 依据：`main/main.c`、`main/demo_*.c`、`components/bsp/src/*.c` @ `c1edee1`
> 所有函数名、调用顺序、参数值均来自源码；未取得的运行时数值已标注【待验证】。

---

## 1. `app_main()` 逐段拆解

【事实】`main/main.c:217-279`，按执行顺序：

| 步 | 代码 | 失败处理 |
| ---: | --- | --- |
| 1 | `ESP_LOGI(TAG, "FoloToy AI Passport BSP demo 启动")` | — |
| 2 | `esp_sleep_get_wakeup_causes()`，非 `UNDEFINED` 时打印位图 | — |
| 3 | 若含 `ESP_SLEEP_WAKEUP_GPIO`：`key_guard_arm(&s_key_guard, esp_timer_get_time(), 10 s)` | — |
| 4 | `bsp_i2c_init()` | **忽略返回值**（失败后续设备自然失联） |
| 5 | `bsp_i2c_scan()` | 忽略返回值 |
| 6 | `bsp_display_init()` | 失败 → 记录引脚日志后 `return`（无 UI 降级） |
| 7 | `bsp_lvgl_init()` | 返回 `NULL` 同上 `return` |
| 8 | `bsp_display_backlight(100)` | 未就绪时静默返回 |
| 9 | `demo_navigation_init(&s_navigation, 7)` | — |
| 10 | `s_ok[0] = true`（Display 已确认） | — |
| 11 | `input_dispatch_init()`：`xQueueCreate(8, sizeof(input_event_t))` + `xTaskCreate(input_task, "demo_input", 4096, prio 5)` | 失败记录 `input_err` |
| 12 | `bsp_button_init(on_key, NULL)`（仅当 11 成功） | 失败则 `input_dispatch_deinit()` 回滚队列 |
| 13 | 若 `s_key_guard.armed`：`bsp_button_read_mv() >= 1900` → `key_guard_sync_released()` | 采样失败按"仍按住"保守处理 |
| 14 | `bsp_audio_init()` → `s_ok[2]` | 软失败 |
| 15 | `bsp_battery_init()` → `s_ok[3]` | 软失败（`ESP_ERR_NOT_FOUND`/`ESP_ERR_TIMEOUT` 均记 false） |
| 16 | `s_ok[4..6] = true`（Wi-Fi/BLE/Low Power 页面内按需初始化） | — |
| 17 | `bsp_lvgl_lock(1000)` → `enter_menu()` → `unlock` → `s_input_ready = true` | 拿锁失败则菜单不建、输入不使能 |
| 18 | 打印 `就绪:Display/Button/Audio/Battery` | — |

【事实】`app_main` 返回后由 IDF 删除 main 任务，此后系统由 **3 个常驻任务 + 1 个系统定时器任务**
驱动（见 §3）。

### 1.1 为什么第 3 步和第 13 步必须存在

【事实】深睡按键唤醒会让芯片在"唤醒键还按着"的状态下重启（`key_guard.h` 注释）。
`button` 组件晚几百毫秒才启动，看到的是已按下的电平，会在 500 ms 后判成长按，
导致"刚开机就触发一个动作"。守卫在唤醒键松手前吞掉所有事件；`deadline = 10 s` 只是
防止卡键把设备变砖的兜底。

【事实】若用户在按键组件开始观测**之前**就松了手，组件从未看到按下，永远不会发 `RELEASE`，
守卫会一直拦到 deadline。所以第 13 步在按键初始化后用真实电压同步一次，已松手立即撤防。
这个 bug 修复写在 `key_guard_sync_released()` 里，并有 `tests/test_key_guard.c` 覆盖。

---

## 2. 启动调用关系图（真实函数）

```
app_main                                     [main.c:217]
├─ esp_sleep_get_wakeup_causes
├─ key_guard_arm                             [key_guard.h]
├─ bsp_i2c_init                              [bsp_i2c.c:11]
│   └─ i2c_new_master_bus
├─ bsp_i2c_scan                              [bsp_i2c.c:34]
│   └─ i2c_master_probe × (0x08..0x77)
├─ bsp_display_init                          [bsp_display.c:134]
│   ├─ display_release_deep_sleep_holds
│   ├─ spi_bus_initialize(SPI2_HOST, DMA_AUTO)
│   ├─ esp_lcd_new_panel_io_spi
│   ├─ esp_lcd_new_panel_st7789
│   ├─ esp_lcd_panel_reset / _init
│   ├─ esp_lcd_panel_io_tx_param × ST7789P3_CMDS[13]
│   ├─ esp_lcd_panel_invert_color / _mirror / _set_gap / _disp_on_off
│   └─ backlight_init (ledc_timer_config + ledc_channel_config)
├─ bsp_lvgl_init                             [bsp_display_lvgl.c:65]
│   ├─ lvgl_port_init                        (创建 LVGL 任务)
│   └─ lvgl_port_lock(0)
│       ├─ lvgl_port_add_disp
│       └─ lv_display_add_event_cb(rounded_flush_event, FLUSH_START)
├─ bsp_display_backlight(100)
├─ demo_navigation_init                      [demo_navigation.c:3]
├─ input_dispatch_init                       [main.c:164]
│   ├─ xQueueCreate(8)
│   └─ xTaskCreate(input_task, "demo_input", 4096, prio 5)
├─ bsp_button_init(on_key, NULL)             [bsp_button.c:197]
│   ├─ adc_oneshot_new_unit(ADC1)
│   ├─ adc_oneshot_config_channel(CH0, 12dB)
│   ├─ adc_cali_create_scheme_curve_fitting
│   └─ ×3: iot_button_create + iot_button_register_cb ×5
├─ bsp_audio_init                            [bsp_audio.c:387]
│   ├─ bsp_i2c_init (幂等)
│   ├─ audio_codec_new_i2c_ctrl(0x18<<1)
│   ├─ i2s_full_duplex_init (i2s_new_channel + init_std_mode ×2 + enable ×2)
│   ├─ audio_codec_new_i2s_data / new_gpio
│   └─ audio_create_codec (es8311_codec_new + esp_codec_dev_new)
├─ bsp_battery_init                          [bsp_battery.c:135]
│   ├─ bsp_i2c_init (幂等)
│   ├─ i2c_master_bus_add_device(0x63, 100kHz)
│   ├─ cw_profile_matches → (可选) cw_update_profile → cw_enter_sleep/active
│   └─ cw_wait_soc_ready (≤50 × 100ms)
└─ bsp_lvgl_lock(1000)
    └─ enter_menu → menu_build             [main.c:74]
        ├─ ui_pixel_screen_create("FoloToy")
        ├─ ×7: ui_pixel_panel_create + lv_label_create
        ├─ ui_pixel_mascot_create
        ├─ menu_refresh
        └─ lv_screen_load
```

---

## 3. FreeRTOS 任务结构

【事实】源码中显式创建的任务：

| 任务 | 创建位置 | 栈 | 优先级 | 职责 |
| --- | --- | ---: | ---: | --- |
| `demo_input` | `main.c:167` | 4096 B | 5 | 阻塞读输入队列，串行处理按键→页面动作 |
| `demo_audio` | `demo_audio.c:167` | 4096 B | 4 | 音频工作任务，播放/录音，按页启停 |
| `demo_sleep` | `demo_low_power.c:274` | 3072 B | 4 | light/deep sleep 执行体，按页启停 |
| `nimble_host` | `demo_ble.c:148` | `NIMBLE_HS_STACK_SIZE` | `configMAX_PRIORITIES-4` | NimBLE host 循环，按页启停 |
| LVGL 任务 | `lvgl_port_init`（依赖内部创建） | 由 `esp_lvgl_port` 2.9.0 默认配置 | 同上 | 渲染、`lv_timer` 回调、flush |
| `esp_timer` 任务 | IDF 系统任务 | 系统配置 | 系统配置 | 执行 `button` 组件轮询与回调 |
| main 任务 | IDF | `CONFIG_ESP_MAIN_TASK_STACK_SIZE`（未在 `sdkconfig.defaults` 覆盖） | 1 | 仅执行 `app_main`，返回后删除 |

【待验证】LVGL 任务与 `esp_timer` 任务的确切栈/优先级取决于 `esp_lvgl_port 2.9.0` 与 IDF 默认
Kconfig，本阶段未构建，**没有取得实际值**。第一阶段应在 `idf.py menuconfig` 与其
`Kconfig` 中读取后写入本表。

【事实】任务生命周期策略：

- 常驻：`demo_input`（全生命周期）。
- 按页启停：`demo_audio`、`demo_sleep`、`nimble_host`、Wi-Fi 相关任务。由 `demo_entry_t.start/stop`
  在页面进入后启动、删除页面前停止。
- 停止采用**有界等待 + 完成确认 + 挂起**：worker 在最后一次共享状态访问后 `xSemaphoreGive`
  然后 `vTaskSuspend(NULL)`；owner 收到确认才 `vTaskDelete`。超时则保留句柄与信号量，
  返回 `ESP_ERR_TIMEOUT`，供后续重试（`demo_audio.c:114-128,176-198`）。

【事实】为什么 worker 不能自杀：`main.c:112-117` 在 `stop()` 失败时直接返回、不删页面，
避免"任务已删但页面还在访问其数据"或反之。这套握手是本项目页面生命周期管理的直接模板。

---

## 4. 按键事件的产生与分发

### 4.1 产生路径

【事实】

```
esp_timer 任务
  └─ iot_button 内部轮询
      └─ button_level(driver)                     [bsp_button.c:90]
          ├─ 每 1000 µs 复用一次平均采样
          ├─ adc_oneshot_read × CONFIG_ADC_BUTTON_SAMPLE_TIMES
          ├─ adc_cali_raw_to_voltage
          ├─ window_of(mv)                        (半开窗口)
          └─ decoder_feed(&s_decoder, window, now) (按键锁 40ms/120ms)
      └─ 命中 → 组件判定 PRESS/CLICK/DOUBLE/LONG/RELEASE
          └─ on_event → s_cb = on_key             [main.c:198]
              ├─ key_guard_consume(ev == RELEASE)
              └─ xQueueSend(s_input_queue, {btn, ev}, 0)
```

【事实】按键锁是**电压解码层**（早于组件事件判定），三个 driver 共享一个 `s_decoder`，
`button_level` 只回答"我这个 index 是否是当前锁定键"。

### 4.2 分发路径

【事实】`input_task` → `process_input`（`main.c:106`）：

```
process_input
├─ navigation_input(btn, ev)             → 5 种导航输入
│   ├─ LONG + OK        → OK_LONG
│   ├─ 非 CLICK         → OTHER
│   └─ CLICK + UP/DOWN/OK → UP/DOWN/OK_CLICK
├─ 若 s_navigation.active >= 0（在页面内）
│   ├─ demo_navigation_handle → EXIT / FORWARD
│   ├─ EXIT：demo->stop() → 失败则 return（不删页面）
│   │        → bsp_lvgl_lock(500) → demo->exit()
│   │        → demo_navigation_complete_exit → enter_menu → unlock
│   └─ FORWARD：demo->key(btn, ev)
└─ 否则（在菜单）
    ├─ OTHER / OK_LONG → 忽略
    ├─ bsp_lvgl_lock(500) 失败 → 忽略
    └─ demo_navigation_handle(..., s_ok[selected])
        ├─ REFRESH → menu_refresh + mascot_jump
        └─ ENTER   → lv_obj_delete(s_menu_scr) → demo->enter()
                     → unlock → demo->start()（锁外启动慢服务）
```

【事实】关键设计点：

1. `OK` 长按返回由 `main.c` **全局拦截**，页面不重复实现（`ai-guide` §4 明确要求）。
2. 进入页面时先删菜单再 `enter()`，保证同时只有一个 screen 存活，节省 LVGL 对象。
3. `start()` 在 `bsp_lvgl_unlock()` **之后**调用，避免慢服务启动期间持锁阻塞渲染。
4. 退出时先 `stop()` 再拿锁删页面，顺序不可颠倒。

【建议】Passport OS L4 的输入管理层直接采用这套"队列 + 单消费者 + 全局拦截"模型，
但把导航目标从"7 项菜单"换成"锁屏/桌面/应用栈"，并新增 `BACK` 语义（当前 OK 长按即 BACK）。

---

## 5. 页面创建与销毁的精确时序

【事实】以 Audio 页为例：

**进入**

```
process_input (demo_input 任务，已持 LVGL 锁)
  ├─ lv_obj_delete(s_menu_scr); s_menu_scr = NULL; s_mascot = NULL
  ├─ demo_audio_enter()
  │    ├─ ui_pixel_screen_create("AUDIO")
  │    ├─ ui_pixel_panel_create / lv_label_create / ui_pixel_mascot_create
  │    └─ lv_screen_load(s_scr)
  ├─ bsp_lvgl_unlock()
  └─ demo_audio_start()            ← 锁外
       ├─ xSemaphoreCreateBinary
       └─ xTaskCreate(audio_task, 4096, prio 4)
```

**退出**（`OK` 长按）

```
process_input (已持 LVGL 锁)
  ├─ demo->stop()
  │    ├─ s_cancel = true
  │    ├─ xTaskNotify(STOP)
  │    ├─ xSemaphoreTake(s_stopped, 2000ms)
  │    │    └─ worker: 退出循环 → xSemaphoreGive → vTaskSuspend(NULL)
  │    ├─ vTaskDelete(task); s_task = NULL
  │    └─ vSemaphoreDelete(s_stopped)
  ├─ demo->exit()  (仍持锁)
  │    └─ lv_obj_delete(s_scr); s_scr/s_status/s_mascot = NULL
  ├─ demo_navigation_complete_exit
  └─ enter_menu()  (重建菜单)
```

【事实】三条不可违反的规则（源码注释 + `ai-guide` §4）：

1. 删 screen 前必须停掉所有可能访问它的任务/定时器。
2. 静态 UI 指针必须置 `NULL`（所有 demo 的 `exit` 都这样做）。
3. `stop()` 失败时**不得**继续删页面（`main.c:113-117` 直接 return）。

【建议】把这套约束固化为 L4 的 `page_close(page)` 唯一入口，页面作者不得自己写
`lv_obj_delete`。

---

## 6. LVGL 的运行机制

【事实】分工：

- **渲染任务**：`lvgl_port_init` 创建，循环执行 `lv_timer_handler()` 与 flush。
- **定时器**：`lv_timer_create` 的回调在渲染任务内执行，**已持锁**，可直接操作对象
  （`demo_battery.c`、`demo_button.c`、`demo_ble.c` 都依赖这一点）。
- **flush 路径**：`esp_lvgl_port` 的 flush → 触发 `LV_EVENT_FLUSH_START` →
  `rounded_flush_event`（`bsp_display_lvgl.c:19`）：
  1. 取当前 draw buffer 与 area；
  2. 逐行调用 `bsp_display_rounded_row_span()` 求可见区间；
  3. 区间外像素写 0（圆角遮罩）；
  4. 若截帧激活 → `bsp_display_capture_record()`；
  5. 交给 port 做 byte swap 与 SPI 传输。

【事实】遮罩作用于**局部绘制缓冲**，因此页面切换、局部刷新期间四角都是纯黑，
不需要每个页面自己画四角装饰。

【事实】`swap_bytes = true` 是必需的：LVGL 输出小端 RGB565，ST7789 SPI 需要高字节在前。
颜色异常时先核对这一个开关，不要同时改 RGB 顺序、反色和面板序列。

【待验证】`CONFIG_LV_DEF_REFR_PERIOD=20` 只是上限；实际帧率受 SPI 80 MHz 与
单缓冲串行限制，需上板用逻辑分析仪或帧计时实测。

---

## 7. 低功耗进入与恢复

### 7.1 light sleep（2 s，可恢复）

【事实】`demo_low_power.c:164-207`：

```
key(OK) → xTaskNotify(sleep_task, LIGHT)
sleep_task:
  ├─ set_status("LIGHT SLEEP: 2 SEC")
  ├─ esp_sleep_enable_timer_wakeup(2 s)
  ├─ bsp_audio_sleep()            (含 ES8311 suspend + 回读校验)
  ├─ bsp_display_backlight(0)
  ├─ esp_light_sleep_start()
  ├─ esp_sleep_disable_wakeup_source(TIMER)
  ├─ bsp_audio_wake()             (失败则记录 "Audio resume failed")
  ├─ bsp_display_backlight(100)
  └─ set_status("LIGHT WAKE: TIMER / Slept: N ms")
```

【事实】只要**尝试过** suspend（即使随后没进 sleep），就必须 `bsp_audio_wake()`，
因为 `bsp_audio_sleep` 可能已停 I2S 后报寄存器校验失败。

### 7.2 deep sleep（5 s 或按键，重启恢复）

【事实】`demo_low_power.c:87-163` 的严格顺序：

```
1. bsp_button_read_mv() 检查是否被按住（< 1900 mV 则拒绝入睡并提示）
2. esp_sleep_enable_timer_wakeup(5 s)          失败 → 留在页面重试
3. bsp_button_prepare_deep_sleep(&level)       失败 → esp_restart()
4. esp_deep_sleep_enable_gpio_wakeup(1<<GPIO0, LOW)
5. bsp_battery_sleep()          (CW2017 先于 ES8311，共用 I2C)
6. bsp_audio_sleep()
7. bsp_audio_prepare_deep_sleep()   (I2S 五脚高阻)
8. bsp_i2c_prepare_deep_sleep()     (SDA/SCL 高阻)
9. bsp_lvgl_lock(1000)             失败 → esp_restart()
10. bsp_display_prepare_deep_sleep() (DISPON off / Sleep In / 背光停 / 安全电平 / hold)
11. RTC_DATA_ATTR 计数 + esp_deep_sleep_start()
12. 若意外返回 → esp_restart()
```

【事实】第 3 步是终端的：ADC 接管时 GPIO0 的**数字**电平读回为 0，不切回数字输入的话，
低电平唤醒条件在入睡瞬间就成立，设备会立刻醒回来（`bsp_button.h` 注释）。

【事实】唤醒后不是"恢复"，而是**重启**：`app_main` 重新跑完整初始化，`RTC_DATA_ATTR`
变量保留计数；`key_guard` 负责屏蔽唤醒键的误触发。

### 7.3 官方"低功耗"与产品需求的差距

【事实】官方只有手动触发的一次性 sleep 演示：
无息屏超时、无自动休眠、无背光渐变、无"按键唤醒后回到原页面"（deep sleep 必然重启）。

【建议】Passport OS 的电源管理需要三层策略（详见 04 文档）：
- 息屏：仅关背光，可恢复；
- light sleep：短时空闲，保留 RAM 与页面状态；
- deep sleep：长时间无操作或低电量，重启恢复，只保留 RTC 计数与必要状态。

【待验证】三种状态的实测电流、唤醒延迟、误唤醒率，全部需要上板测量。

---

## 8. 无线模块的启停模型（可复用的模式）

【事实】Wi-Fi 与 BLE 都不常驻，由页面持有：

- `demo_radio.c` 只负责一次性 `nvs_flash_init` / `esp_netif_init` / `esp_event_loop_create_default`，
  失败**不擦 NVS**。
- `demo_wifi_start()` 创建 netif、初始化驱动、注册事件；`stop()` 反序停止并释放。
- `demo_ble_start()`：`nimble_port_init` → 建信号量 → `ble_svc_gap_init/gatt_init` →
  `ble_svc_gap_device_name_set` → 设 `reset_cb/sync_cb` → `xTaskCreatePinnedToCore(host_task)`。
- `demo_ble_stop()`：`ble_gap_adv_stop` → `nimble_port_stop` → 等 `s_host_stopped`（2 s）→
  `vTaskDelete` → `nimble_port_deinit`。启动失败时因 host 任务未创建，直接 deinit，
  不调 `nimble_port_stop`（会返回 `BLE_HS_EALREADY`）。

【建议】Passport OS 的 BLE 服务应改为**常驻**（因为是产品核心链路），因此不能照抄
"页面启停"模型；但启动失败回滚顺序、host 任务自持与有界停止握手必须照抄。

---

## 9. 启动时序上的风险点（本项目必须处理）

| # | 风险 | 依据 | 处理建议 |
| ---: | --- | --- | --- |
| 1 | `bsp_i2c_init()` 返回值被忽略 | `main.c:229` | L4 改为检查并降级（无 I2C → 电量不可用、音频不可用） |
| 2 | 按键队列建好但按键初始化失败时 `s_input_ready` 仍可能为 true | `main.c:250,274` | L4 用状态机而非布尔量 |
| 3 | 菜单在 `bsp_lvgl_lock(1000)` 失败时完全不显示，但程序继续运行 | `main.c:271` | 加"UI 启动失败"可见状态（背光慢闪或深睡） |
| 4 | 电池初始化最长阻塞 5 s | `bsp_battery.c:126-133` | 移到独立任务，不阻塞首帧 |
| 5 | deep sleep 前置检查只按电压判断，250 ms 竞态窗口仍可能被按住 | `demo_low_power.c:128-132` | 缩短窗口或在第 4 步后再次读 `level` 并回退 |
| 6 | 页面 `start()` 失败只打日志，页面仍可进入 | `main.c:145-148` | L4 把 start 失败视为进入失败，自动返回上一层 |

【建议】第 1、2 项属于"官方基线可接受的简化"，但对产品是缺陷；在 Passport OS 的
L4 初始化器中必须改为显式状态机。
