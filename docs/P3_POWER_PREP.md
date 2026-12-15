# P3 低功耗前置分析（P2.6g 产物）

> 【P3.1 修订】本文件 §2.2 关于"ADC 阶梯无法 GPIO 唤醒"的判断**已作废**，
> 见该节新内容与 `docs/phase3/P3.2_WAKEUP_PLAN.md`。其余结论不变。
>
> 结论先说：**现在"熄屏"只关背光并锁屏，CPU、LVGL、定时器、电量轮询都还在跑。**
> 这不是低功耗状态，功耗实测本轮 **NOT RUN**（无电流表）。本文件只记录现状与可复用接口，
> 不在 P2.6 实现任何休眠策略。

---

## 1. 熄灭后仍在运行的东西

| 模块 | 周期 / 触发 | 熄屏后是否继续 | 说明 |
| --- | --- | --- | --- |
| LVGL 渲染任务 | 由 esp_lvgl_port 定时驱动 | **继续** | 桌面/锁屏时钟每秒变一次 → 每秒都有脏区 → 每秒 SPI 刷屏（背光 0，但像素在送） |
| nav 心跳 `lv_timer` | 1 Hz | **继续** | 电源状态机、状态栏刷新都挂在这里 |
| `app_maint` 任务 | 10 s | **继续** | CW2017 电量轮询 + `[MEM]` 日志 + 每小时时间落盘 |
| `esp_timer` 任务 | 事件驱动 | **继续** | 系统定时器服务 |
| FreeRTOS Timer 任务 | — | **继续** | `iot_button` 的内部定时 |
| 按键采样 | ADC 轮询（`iot_button` + BSP 阶梯解码） | **继续** | 三键是 **ADC 阶梯**，不是 GPIO 中断 |
| LCD 控制器 | SPI 写入 | 控制器仍上电（未发 SLPIN） | 只有 `bsp_display_prepare_deep_sleep()` 会发 0x28/0x10 |
| ES8311 | 未初始化 | 否 | P1 起就没调用 `bsp_audio_init()` |
| CW2017 | I²C 读 | 每 10 s | 电量计 |

**这意味着**：从"背光 0"到真正省电之间，还有一大段可优化空间（停 LVGL、停心跳、面板 SLPIN、
降频/light sleep）。这部分属于 P3。

---

## 2. 可复用的官方接口（BSP 已提供）

| 接口 | 位置 | 用途 | 注意 |
| --- | --- | --- | --- |
| `bsp_display_prepare_deep_sleep()` | `bsp_display.h` | 关显示、ST7789 进 Sleep In、停背光 PWM、把 SPI/背光引脚置安全电平 | **为 deep sleep 设计**：调用后必须立即深睡或重启，不能用于"熄屏待机" |
| `bsp_lvgl_lock/unlock` | 同上 | 在停止 LVGL 前取得锁 | 端口互斥是递归的 |
| `bsp_i2c_prepare_deep_sleep()` | `bsp_i2c.h` | 深睡前释放 I²C | 同上 |
| `esp_lcd_panel_disp_sleep()` | IDF | 面板 SLPIN（可逆） | BSP 未单独暴露，需要自己加一层薄封装 |
| `esp_pm_configure()` / `CONFIG_PM_ENABLE` | IDF | DFS + light sleep | **当前未启用**（`CONFIG_PM_ENABLE` 未设置），CPU 固定 160 MHz |

### 2.1 若要做"熄屏待机"（P3 第一步，最小改动）

建议顺序（都不需要改 BSP 核心）：

1. 熄灭时：`bsp_lvgl_lock` → 停止 1 Hz 心跳（或让它空转）→ `lvgl_port_stop`（或把 LVGL 任务挂起）
   → `esp_lcd_panel_disp_sleep(panel, true)` → 解锁；
2. 唤醒时反向：`disp_sleep(false)` → 强制整屏重绘 → 恢复心跳；
3. `CONFIG_PM_ENABLE` + `esp_pm_configure(max_freq=80MHz, light_sleep_enable=true)`。

### 2.2 三键 ADC 阶梯**不是**障碍（P3.1 已纠正）

【原文结论作废】本节曾写"三键 ADC 阶梯是浅睡的最大障碍…本机没有可唤醒引脚"。
重读上游 `c1edee11` 的 `demo_low_power.c` 与 `bsp_button.c/h` 后确认**官方已有完整方案**：

- 任一键都把 **GPIO0** 拉低（0mV / 300mV / 595mV，都远低于 VIH≈825mV）；
- `bsp_button_prepare_deep_sleep()` 会**停按键设备 + 释放 ADC + 把 GPIO0 交回数字输入+上拉**
  （必须这样做：ADC 接管时数字电平读回 0，不恢复则唤醒条件入睡即成立）；
- `esp_deep_sleep_enable_gpio_wakeup(1ULL << GPIO0, LOW)` 武装唤醒。

**可逆性**：`bsp_button_prepare_deep_sleep()` 的技术动作与 deep sleep 无关，
而 `bsp_button_init()` 可重复重建全部资源——**暂停/恢复对已经存在**。
详见 `docs/phase3/P3.2_WAKEUP_PLAN.md`（8 问分析）。

### 2.2.1 恢复原结论中仍然成立的部分

- ADC 采样本身需要 CPU 醒来：所以睡眠前**必须**停掉 ADC（用上面的暂停接口），
  而不是"带着 ADC 轮询入睡"；
- 不能改用内部上拉（45kΩ 精度差，三档会被挤到 0~154mV）——`bsp_pins.h` 已注明；
- 入睡前要拒绝"按键被按住"（`bsp_button_read_mv() > BSP_BTN_MV_RELEASED_MIN`）。

### 2.3 定时器对休眠的影响

- `CONFIG_FREERTOS_HZ=1000`、`esp_timer` 与 `iot_button` 的周期定时都会阻止 tickless idle。
- 若要 light sleep：需保证最小定时粒度 > 睡眠时长，或使用 `esp_pm` 的 lock 机制让
  LVGL/心跳在熄屏期间不持锁。

### 2.4 RTC 时间连续性（已有）

- `CONFIG_NEWLIB_TIME_SYSCALL_USE_RTC_HRT=y`：`time()` 由 RTC + systimer 计时，
  `settimeofday()` 写 RTC_BOOT_TIME。**light sleep / deep sleep 唤醒后时间连续**，
  这一点 P2.3 已实测（软重启连续），P3 不需要重做。
- 本地闹钟唤醒可依赖 RTC 定时器 + `esp_sleep_enable_timer_wakeup()`。

### 2.5 BLE 常连接与休眠（未来）

- 若 P3 之后要做 BLE：连接间隔（如 100 ms）本身就要求周期性醒来，
  与 light sleep 的收益直接冲突；届时需要按"连接态 / 空闲态"分别定策略。
- 该部分本轮不实现，也不引入 NimBLE（见 `BLE_REFERENCE.md`）。

---

## 3. 功耗实测（NOT RUN）

| 场景 | 期望测点 | 状态 |
| --- | --- | --- |
| 10% / 50% / 80% / 100% 背光 | 电池端电流 | **NOT RUN** |
| 暗屏（背光 10%） | 同上 | **NOT RUN** |
| 熄屏（背光 0） | 同上 | **NOT RUN** |
| 熄屏 + 停止 LVGL（P3 目标态） | 同上 | **NOT RUN** |

原因：当前只有 USB 供电，没有电流表/功耗分析仪；USB 输入电流也不等于电池放电电流
（充电与系统供电混在一起），不能拿来做结论。

需要的最小工具：USB 电流表（如 UM25/UT658）串在供电线上，且**断开电池充电**测放电；
或电池串接电流表。到货后按上表补测即可，不需要改固件。
