# 02 BSP 接口与硬件开发规范

> 上游基线：`c1edee1`，代码路径 `components/bsp/**`
> 本文所有函数名、常量、行为均来自源码逐行核对；与官方硬件指南冲突处已在 §8 列出。
> 标记：【事实】源码确认；【建议】本项目用法；【待验证】需实测。

---

## 1. 总览与使用原则

【事实】BSP 对外只有 6 个功能头文件 + 1 个常量头文件（`components/bsp/include/`）：

| 头文件 | 模块 | 前置依赖 |
| --- | --- | --- |
| `bsp_pins.h` | 引脚/总线/时序常量（无函数） | 无 |
| `bsp_i2c.h` | 共享 I2C 总线 | 无 |
| `bsp_display.h` | LCD、背光、LVGL 接入与锁 | `bsp_display_init()` 先于 LVGL |
| `bsp_display_capture.h` | 刷屏区域截帧（纯 C） | 可选，需 display 已初始化 |
| `bsp_button.h` | 三键 ADC 事件 | 依赖内部自建 ADC1 |
| `bsp_audio.h` | ES8311 + I2S | 内部自动 `bsp_i2c_init()` |
| `bsp_battery.h` | CW2017 | 内部自动 `bsp_i2c_init()` |

【事实】初始化顺序（`main/main.c:229-266` 与各 init 内部依赖共同确定）：

```
bsp_i2c_init → bsp_i2c_scan → bsp_display_init → bsp_lvgl_init → backlight
                                    ↓
              input queue/task → bsp_button_init(cb) → bsp_audio_init → bsp_battery_init
```

【建议】Passport OS 固定这一顺序，并把它写进 L4 的 `sys_init()`。理由：

- `bsp_audio_init` / `bsp_battery_init` 内部会调 `bsp_i2c_init()`（幂等），但**扫描必须显式
  在两者之前**，否则总线已被设备占用后仍能扫到，日志会误导排障。
- `bsp_lvgl_init()` 要求 `bsp_display_init()` 已成功（`bsp_display_lvgl.c:67-70` 直接检查
  `bsp_display_panel()` 非空）。
- 按键回调可能在初始化完成后任意时刻触发，因此事件队列必须先于 `bsp_button_init` 建好
  （`main.c:246-250` 就是这个顺序，失败则连带回滚）。

【事实】失败语义分两档：

- **硬依赖**：显示/LVGL 失败 → `app_main` 直接 `return`，不做串口菜单降级（`main.c:234-239`）。
- **软依赖**：按键/音频/电池失败 → 菜单项标 `[FAIL]`，其余功能照常（`main.c:265-266`）。

---

## 2. `bsp_i2c` —— 共享总线

**文件**：`include/bsp_i2c.h`、`src/bsp_i2c.c`（81 行）

【事实】接口：

| 函数 | 说明 |
| --- | --- |
| `esp_err_t bsp_i2c_init(void)` | 幂等；已初始化直接 `ESP_OK` |
| `i2c_master_bus_handle_t bsp_i2c_bus(void)` | 未初始化返回 `NULL` |
| `esp_err_t bsp_i2c_scan(void)` | 扫 `0x08..0x77`，逐个 `i2c_master_probe(bus, addr, 50)` |
| `esp_err_t bsp_i2c_prepare_deep_sleep(void)` | SDA/SCL 切高阻输入（禁用内部上下拉） |

【事实】硬件资源：`I2C_NUM_0`，SDA=GPIO10，SCL=GPIO7，`clk_source=I2C_CLK_SRC_DEFAULT`，
`glitch_ignore_cnt=7`，`enable_internal_pullup=true`。ES8311 7 位地址 `0x18`，CW2017 `0x63`。

【事实】线程安全：`i2c_new_master_bus` 只在首次调用执行；句柄由本模块独占。
无互斥锁，但底层 `i2c_master_*` 事务在驱动内串行化。

### 2.1 两个必须遵守的陷阱

【事实】`bsp_i2c.c:35-45` 的注释记录了一次实测故障：**不要为扫描另开临时总线**。
在同一个 port 上二次 `i2c_new_master_bus()` 必然失败，但 IDF 5.5.3 的 `i2c_common.c`
在"已被 acquire"分支仍会把正式 bus 对象交给调用方，随后错误清理路径
`i2c_master_bus_destroy()` → `i2c_common_deinit_pins()` 会把 SDA/SCL 从 I2C 外设上解绑。
症状：满屏 `reset hardware failed`，ES8311 与 CW2017 同时失联，极难反查。

【事实】`bsp_i2c_prepare_deep_sleep()` 是**终端操作**：调用后禁止再发起任何 I2C 事务，
必须立即 `esp_deep_sleep_start()` 或重启。板上外部上拉电阻的静态电流不受软件控制。

【建议】L4 的电源管理模块把"最后一个 I2C 事务"作为显式状态机节点，避免在 deep sleep
序列中途还有电池轮询定时器在跑。官方 `demo_low_power.c:140-146` 的顺序是
CW2017 → ES8311 → I2S 引脚 → I2C 引脚 → LCD，必须照抄这个次序。

---

## 3. `bsp_display` —— 屏幕与背光

**文件**：`include/bsp_display.h`、`src/bsp_display.c`（288 行）、`src/bsp_display_rounding.c`

【事实】接口：

| 函数 | 返回 | 说明 |
| --- | --- | --- |
| `esp_err_t bsp_display_init(void)` | `esp_err_t` | 幂等；失败回滚本次资源，可重试 |
| `esp_lcd_panel_handle_t bsp_display_panel(void)` | 句柄或 `NULL` | 直接 `draw_bitmap` 时用 |
| `esp_lcd_panel_io_handle_t bsp_display_io(void)` | 句柄或 `NULL` | LVGL 接入用 |
| `void bsp_display_backlight(uint8_t percent)` | — | 0..100，>100 截断；背光未就绪时静默返回 |
| `esp_err_t bsp_display_prepare_deep_sleep(void)` | `esp_err_t` | **终端**接口，调用后必须立即睡/重启 |

【事实】硬件配置（`bsp_pins.h` + `bsp_display.c`）：

| 项 | 值 |
| --- | --- |
| 面板 | ST7789P3，240 × 320，竖屏 |
| 总线 | `SPI2_HOST`，MOSI=GPIO9，SCLK=GPIO8，CS=GPIO1，DC=GPIO20 |
| 时钟/模式 | 80 MHz，SPI mode 0，cmd 8 bit / param 8 bit |
| MISO | 无（`miso_io_num = -1`），**不能读屏** |
| RST | `-1`，走 `esp_lcd_panel_reset()` 的 SWRESET |
| 反色 | `BSP_LCD_INVERT_COLOR=1` → `esp_lcd_panel_invert_color(true)` |
| 镜像/gap | `mirror(false,false)`，`set_gap(0,0)` |
| DMA | `SPI_DMA_CH_AUTO`，`max_transfer_sz = 240 × 80 × 2 = 38400 B` |
| 队列深度 | `trans_queue_depth = 10` |
| 背光 | GPIO21，`LEDC_LOW_SPEED_MODE` / `LEDC_TIMER_0` / `LEDC_CHANNEL_0`，5 kHz，10 bit |

【事实】厂商初始化序列 `ST7789P3_CMDS[]`（`bsp_display.c:84-100`）共 13 条：
`0xB2 PORCTRL`、`0xB7 GCTRL`、`0xBB VCOMS`、`0xC0 LCMCTRL`、`0xC2 VDVVRHEN`、`0xC3 VRHS`、
`0xC4 VDVSET`、`0xC6 FRCTRL2`、`0xD0 PWCTRL1`（**连续发两次**，后一条覆盖前一条）、`0xD6`、
`0xE0` 正伽马、`0xE1` 负伽马（延时 10 ms）。
源码注释明确：这是**面板厂参考例程的值，不是 ST7789 通用默认值**，换屏必须重新索取。
`SLPOUT / COLMOD / INVON / DISPON / MADCTL` 由 `esp_lcd` 内置驱动代发，不得手写 `0x36`。

### 3.1 资源与线程安全

【事实】

- SPI2 由显示独占；`bsp_display_init()` 前若发现 `s_panel/s_io/s_bus_ready` 残留，
  直接返回 `ESP_ERR_INVALID_STATE` 并拒绝覆盖（`:141-144`）。
- 失败回滚严格逆序：`panel_del → panel_io_del → spi_bus_free`，任一失败即保留句柄并报错。
- `bsp_display_backlight()` 可在任意任务调用（`ledc_set_duty` + `ledc_update_duty`），
  但**不要**在 LVGL 渲染任务里频繁调用，会引入额外 PWM 更新开销。
- `bsp_display_init()` 会先调用 `display_release_deep_sleep_holds()`，解除上次 deep sleep
  留下的全局/单引脚 hold。这一步是唤醒后能正常点屏的前提。

### 3.2 deep sleep 序列（`bsp_display_prepare_deep_sleep`）

【事实】执行顺序：

1. `esp_lcd_panel_disp_on_off(false)`（DISPON off）
2. `esp_lcd_panel_disp_sleep(true)`（Sleep In）
3. `bsp_display_backlight(0)` + `ledc_stop(..., 0)`
4. `display_set_safe_levels()`：CS=1、SCLK/MOSI/DC/BL=0，全部 `GPIO_MODE_OUTPUT`、无上下拉
5. 逐脚 `gpio_hold_en()`，最后 `gpio_deep_sleep_hold_en()`

【事实】调用前提：必须已阻止 LVGL 继续刷屏（官方做法是 `bsp_lvgl_lock(1000)` 拿住锁不再释放，
见 `demo_low_power.c:150-155`）。调用后只能 `esp_deep_sleep_start()` 或 `esp_restart()`。

【建议】Passport OS 的"息屏"不能用这个接口——它是终端的。真正可恢复的息屏只需
`bsp_display_backlight(0)`；deep sleep 只在自动关机策略触发时使用。

---

## 4. `bsp_lvgl` —— LVGL 接入（在 `bsp_display.h` 内）

**文件**：`src/bsp_display_lvgl.c`（141 行）

【事实】接口：

| 函数 | 说明 |
| --- | --- |
| `struct _lv_display_t *bsp_lvgl_init(void)` | 启动 port 与渲染任务；失败返回 `NULL` |
| `bool bsp_lvgl_lock(int timeout_ms)` | 递归锁；未就绪或超时返回 `false` |
| `void bsp_lvgl_unlock(void)` | 仅在与成功 lock 配对时调用 |

【事实】port 配置（`:88-101`）：

| 项 | 值 | 说明 |
| --- | --- | --- |
| `buffer_size` | `240 × 40 = 9600 px`（RGB565 → 19200 B） | 单缓冲 |
| `double_buffer` | `false` | 避免挤压音频/Wi-Fi 内部 RAM |
| `buff_dma` | `true` | DMA 直接可用 |
| `swap_bytes` | `true` | LVGL 小端 → ST7789 需高字节在前 |
| `rotation` | `{swap_xy=false, mirror_x=false, mirror_y=false}` | port 注册时会重下 MADCTL，覆盖 `bsp_display.c` 的设置 |

【事实】圆角遮罩：常量 `BSP_LVGL_SCREEN_RADIUS = 30`。实现挂在 `LV_EVENT_FLUSH_START`，
在回调里按 `bsp_display_rounded_row_span()` 计算每行可见区间，把区间外像素写 0，
随后才投递截帧钩子。**没有使用根 screen 的 `clip_corner`**，因为全屏圆角裁剪需要 ARGB
中间层，在无 PSRAM 的机器上会耗尽内存（`:125-127` 注释）。

【事实】注册与遮罩回调在同一个 `lvgl_port_lock(0)` 临界区内完成，先于第一帧 flush。
注册失败时 `lvgl_port_remove_disp()` 并保留已初始化的 port 供重试；port 自身初始化失败
则标记 `s_port_init_failed`，要求重启（依赖没有公开的异步 deinit 完成握手）。

### 4.1 线程规则（违反必现花屏或断言）

【事实】

- LVGL 定时器回调运行在 LVGL 上下文，可直接操作对象。
- 按键回调**不得**访问 LVGL（它在共享 `esp_timer` 任务里）。
- 其他 FreeRTOS 任务操作 `lv_*` 必须持有 `bsp_lvgl_lock()`，且每条成功路径都要 unlock。
- `bsp_lvgl_lock()` 在 `s_disp == NULL` 时直接返回 `false`——此时**不要**调用 unlock。

【建议】L5 统一封装 `ui_lock()/ui_unlock()` 宏，禁止在业务代码里直接写 `bsp_lvgl_lock`
与 `if (!lock) return;`，避免遗漏解锁。

---

## 5. `bsp_display_capture` —— 截帧钩子

**文件**：`include/bsp_display_capture.h`、`src/bsp_display_capture.c`（34 行）

【事实】接口：

| 函数 | 说明 |
| --- | --- |
| `bool bsp_display_capture_begin(cb)` | `cb` 为 NULL 或已有捕获时返回 `false`（不支持嵌套） |
| `void bsp_display_capture_end(void)` | 可在回调内调用，当前区域后停止 |
| `bool bsp_display_capture_active(void)` | flush 路径据此跳过工作 |
| `void bsp_display_capture_record(x,y,w,h,pixels,stride)` | 设备内部/主机测试用 |

【事实】区域结构 `{x, y, w, h, pixels, stride}`，坐标为屏幕空间，`stride` 是**每行字节数**
且可能大于 `w*2`；`pixels` 归渲染器所有，仅回调内有效；区域按 flush 顺序到达，
只有整轮刷新后才拼得齐整帧；回调运行在 LVGL 渲染任务，**只能做有界 memcpy**，
不得写 USB/Flash、不得取 LVGL 锁、不得阻塞。

【建议】Passport OS 第一版**不使用**该接口。它的合理用途是后期做"串口截屏调试"
（官方 `docs/reference/y2lin/serial-screenshot-protocol.zh_CN.md`）或 UI 回归截图，
不应进入产品主路径。

---

## 6. `bsp_button` —— 三键 ADC

**文件**：`include/bsp_button.h`、`src/bsp_button.c`（321 行）

【事实】接口：

| 函数 | 说明 |
| --- | --- |
| `esp_err_t bsp_button_init(bsp_btn_cb_t cb, void *user)` | 幂等；成功时更新回调；失败回滚 ADC 与按键 |
| `esp_err_t bsp_button_prepare_deep_sleep(int *level)` | **终端**：停按键、放 ADC、脚交回数字输入 |
| `uint32_t bsp_button_glitch_count(void)` | 累计被按键锁吸收的异常读数 |
| `int bsp_button_read_mv(void)` | 当前 ADC 电压 mV；失败 `-1` |

【事实】枚举：`BSP_BTN_UP=0`、`BSP_BTN_DOWN=1`、`BSP_BTN_OK=2`；
事件：`PRESS`、`CLICK`、`DOUBLE`、`LONG`、`RELEASE`（`RELEASE` 追加在末尾以保持既有取值）。

### 6.1 硬件与判定

【事实】电路：3.3 V 经**外部 10 kΩ** 上拉到 GPIO0（ADC1_CH0），三键分别串 0 Ω / 1 kΩ / 2.2 kΩ 接地。

| 状态 | 理论电压 | 窗口 `BSP_BTN_MV_TABLE` |
| --- | ---: | --- |
| UP | ~0 mV | `[0, 150)` |
| DOWN | ~300 mV | `[150, 447)` |
| OK | ~595 mV | `[447, 1900)` |
| 松开 | ~3300 mV | 不属于任何窗口；`BSP_BTN_MV_RELEASED_MIN = 1900` |

【事实】ADC 配置：`ADC_ATTEN_DB_12`（量程约 0–3100 mV），`ADC_BITWIDTH_DEFAULT`，
curve-fitting 校准。每轮轮询对 `CONFIG_ADC_BUTTON_SAMPLE_TIMES` 次读数取平均，
三键**共用**一次采样（缓存 1000 µs）。

【事实】按键锁（`decoder_feed`，`:68-88`）：

- 空闲态：新窗口连续稳定 `BSP_BTN_CONFIRM_MS = 40 ms` 才判为按下；
- 已锁定：任何不同读数（含松开态）连续 `BSP_BTN_HOLD_MS = 120 ms` 才改判；
- 效果：按下晚约 40 ms、抬起晚约 120 ms；实测按压时长多约 80 ms；
- `bsp_button_glitch_count()` 在长按期间持续增长 = 触点断续。

【事实】组件时序由 BSP 显式下发：`short_press_time = 180 ms`、`long_press_time = 500 ms`
（不依赖 `button` 组件 Kconfig 的 180/1500 ms 默认值）。

### 6.2 资源与约束

【事实】

- ADC1 是 unit 级独占资源。BSP 自建**唯一** `adc_oneshot_unit_handle_t` + 唯一校准句柄，
  三个按键用静态 `bsp_adc_button_t` 驱动接入 `iot_button`。**不得再建第二个 ADC1 unit**，
  否则 `adc1 is already in use`。
- 回调运行在 `button` 组件使用的共享 `esp_timer` 任务，只能入队或有界操作。
- 一次只报告一个键：两键同按的电压不落在任何窗口，**不要设计组合键**。
- `bsp_button_prepare_deep_sleep()` 前提：`button_cleanup()` 必须完全成功（三个 driver 都已删、
  ADC unit 已释放），否则拒绝切回数字输入并返回错误——此时应 `esp_restart()`。
- 切回数字输入后需 `vTaskDelay(20 ms)` 等上拉建立，再 `gpio_get_level()` 回填 `level`（1=松开）。
- 调用后按键在本次运行中永久失效。

【待验证】`BSP_BTN_MV_TABLE` 的窗口是理论分压值。官方要求逐板实测重标（Button 测试页提供
实时 mV）。本项目应在第一阶段用官方 Button 页采集三档实测值，并记录到自己的标定表。

---

## 7. `bsp_audio` —— ES8311 与 I2S

**文件**：`include/bsp_audio.h`、`src/bsp_audio.c`（570 行）、`src/bsp_es8311_sleep_check.c`

【事实】接口：

| 函数 | 说明 |
| --- | --- |
| `esp_err_t bsp_audio_init(void)` | 幂等；失败释放 codec/I2S 并可重试 |
| `esp_err_t bsp_audio_set_format(hz, bits, ch)` | 使用 PCM 前的必要步骤；同格式复用 |
| `esp_err_t bsp_audio_write(const void *pcm, size_t bytes)` | **阻塞** |
| `esp_err_t bsp_audio_read(void *pcm, size_t bytes)` | **阻塞** |
| `void bsp_audio_set_volume(uint8_t percent)` | 0..100 % |
| `esp_err_t bsp_audio_sleep(void)` | light/deep sleep 前强制 suspend；幂等 |
| `esp_err_t bsp_audio_wake(void)` | light sleep 后恢复原格式与音量；幂等 |
| `esp_err_t bsp_audio_prepare_deep_sleep(void)` | **终端**：I2S 五脚切高阻 |

【事实】硬件：I2S0 全双工，master 模式；MCLK=GPIO6、BCLK=5、WS=3、DOUT=2、DIN=4；
`PA_CTRL = -1`（功放常通，不受软件控制）。`dma_desc_num=6`、`dma_frame_num=240`、
`mclk_multiple=256`、16 bit slot、双 slot 物理总线；对外演示格式 16 kHz/16 bit/单声道。

【事实】codec 创建参数（`audio_create_codec`，`:356-385`）：
`codec_mode = BOTH`、`master_mode = false`、`use_mclk = true`、
`hw_gain = {pa_voltage 5.0, codec_dac_voltage 3.3}`、**`no_dac_ref = true`**（单声道录音必需，
否则录音恒零）、`pa_pin = -1`。

### 7.1 必须绕开的四个坑（源码注释均有实测依据）

1. **`esp_codec_dev_open()` 对已打开设备直接返回 OK 且不重配采样率。** 所以格式变化必须
   `close → open`；`bsp_audio_set_format` 已实现，不要删。
2. **open 之后不要手写 ES8311 REG01–REG06 时钟分频**，驱动已按采样率与 256×fs MCLK 算好。
3. **close/open 前后需要一次 I2S enable**（`audio_prepare_i2s_reopen`），因为 codec-dev 内部
   会先 `disable`，而 `disable` 要求通道处于 RUNNING。
4. **`esp_codec_dev 1.6.2 会吞掉部分控制口/数据口错误**，因此 BSP 用 `s_checked_ctrl` /
   `s_checked_data` 包装层记录首个 `s_io_error`，再判断成功与否（`:35-124`）。

### 7.2 休眠路径

【事实】`bsp_audio_sleep()`：

1. `audio_delete_codec()`（释放 codec 对象，保留 I2C 总线与 I2S 通道）；
2. `es8311_force_sleep()`：按 `s_es8311_sleep_sequence[]` 写 15 条寄存器
   （`0x32,0x17,0x0E,0x12,0x14,0x0D,0x15,0x02,0x00,0x00,0x01,0x01,0x45,0x0D,0x02`），
   再回读 6 个关键寄存器；失败等 5 ms 重试一次；
3. `audio_disable_i2s_channels()` 显式停 TX/RX。

回读校验规则（`bsp_es8311_sleep_check.c`）：REG0E 期望 `0xFF` 但**只比较 bit6:0**（掩码
`0x7F`），读到 `0x7F` 或 `0xFF` 都通过；其余寄存器全字节比较。

【事实】`bsp_audio_wake()` 以休眠前格式重新 `open`；失败则回到 sleeping 状态并保留错误，
不得假报成功。codec 引用释放失败（`s_codec_release_failed`）需要重启，后续 init 直接
返回 `ESP_ERR_INVALID_STATE`。

【事实】`bsp_audio_prepare_deep_sleep()` 把 MCLK/BCLK/WS/DOUT/DIN 设为无上下拉高阻输入，
**只能用于 deep sleep**，light sleep 用了会导致唤醒后 I2S 引脚路由丢失（需重启恢复）。

### 7.3 使用注意

【事实】

- `bsp_audio_read/write` 阻塞，**不得**在按键回调或 LVGL 任务中调用；官方放在独立 4 KB 栈任务。
- 麦克风模拟增益固定 30 dB（`esp_codec_dev_set_in_gain(30.0f)`），与输出音量（0–100 %）不是同一概念。
- 3 s@16 kHz 录音缓冲 96 KB 是当前最大瞬时堆分配，无 PSRAM 下可能失败；新增长录音应流式分块。
- 持续播放 BGM + Flash 写入需评估 `CONFIG_I2S_ISR_IRAM_SAFE`，官方硬件指南 §8.1 有完整分析。

【待验证】ES8311 软件 suspend 不切断 3.3 V 供电，功放也不受控，实际待机电流需实测。

---

## 8. `bsp_battery` —— CW2017

**文件**：`include/bsp_battery.h`、`src/bsp_battery.c`（248 行）

【事实】接口：

| 函数 | 说明 |
| --- | --- |
| `esp_err_t bsp_battery_init(void)` | 芯片不应答返回 `ESP_ERR_NOT_FOUND`；SOC 就绪超时返回 `ESP_ERR_TIMEOUT`（软降级） |
| `int bsp_battery_soc(void)` | 0..100；读失败或 >100 返回 `-1` |
| `int bsp_battery_mv(void)` | mV；读失败 `-1` |
| `esp_err_t bsp_battery_sleep(void)` | **终端**：写 `0xF0` 并回读校验，重试一次 |

【事实】寄存器与换算：

| 寄存器 | 用途 |
| --- | --- |
| `0x00` VERSION | 在位检测 |
| `0x02/0x03` VCELL | 14 bit，`raw × 312.5 µV` |
| `0x04/0x05` SOC | 高字节 = 整数 %；>100 视为未就绪 |
| `0x08` CONFIG | `0x00` 正常 / `0x30` 复位 / `0xF0` 睡眠 |
| `0x0B` SOC_ALERT | bit7 = profile UPDATE_FLAG |
| `0x10..0x5F` PROFILE | 80 字节电芯参数 |

【事实】当前 profile：万锂新能源 500 mAh，profile2 / XIL40X，2026-10-20，
`_Static_assert(sizeof(profile) == 80)` 强制长度。逻辑：读 UPDATE_FLAG → 逐字节比对 80 B →
不匹配则在睡眠态写入、读回校验、置标志、`0x30 → 0x00` 重启 → 轮询 SOC（最多 50 × 100 ms = 5 s，
要求 SOC ≤ 100 且电压 ≥ 2500 mV）。

【事实】软降级（commit `7798c40`）：等待超时后保留句柄、`s_ready` 保持 false，
`soc()/mv()` 仍读芯片当前值；重试 init 只重跑等待段，不重新写 profile。

【事实】I2C 速率固定 100 kHz，事务超时 100 ms。

【建议】L4 电量服务：1 s 轮询太频繁（每次两笔 I2C），改为 10–30 s，并在屏幕唤醒时立即刷新一次。
`-1` 时 UI 显示 `--`，不得当作 0 %。

【待验证】SOC 精度取决于电芯与 profile 匹配度。当前仅做了"写入 + 就绪"验证，
没有充放电曲线标定，**不能对外宣称电量准确**。

---

## 9. 资源所有权与冲突矩阵

【事实】汇总（来源：硬件指南 §3.1 + 源码）：

| 资源 | 所有者 | 共享/冲突规则 |
| --- | --- | --- |
| `SPI2_HOST` | `bsp_display` | 独占；无 MISO |
| `LEDC timer0 / channel0` | `bsp_display`（背光） | 新 PWM 必须换 timer/channel |
| `ADC1` + 校准句柄 | `bsp_button` | unit 级独占，不得再建 |
| `I2C_NUM_0` | `bsp_i2c` | ES8311 + CW2017 共用；不得重建总线 |
| `I2S_NUM_0` | `bsp_audio` | TX/RX 全双工共用 MCLK/BCLK/WS |
| `USB Serial/JTAG`（GPIO18/19） | 控制台 | 不能改作普通 GPIO |
| GPIO21 | 背光 | 与 UART0 默认 TX 冲突 → 控制台不能回退 UART0 |
| GPIO0 | 按键 ADC + deep sleep 唤醒 | 同时是 strapping 脚，改动需复核启动 |
| NVS / `esp_netif` / 默认 event loop | 应用层（`demo_radio.c`） | 一次性初始化，失败不得擦 NVS |
| Wi-Fi / NimBLE 协议栈 | 各自页面 | 进入启动、退出释放，不同时常驻 |

---

## 10. 官方文档与源码不一致清单

【事实】逐项核对结果（这是本阶段最有价值的发现之一）：

| # | 官方文档说法 | 源码实际 | 影响 |
| --- | --- | --- | --- |
| 1 | LVGL 缓冲 `240×20`，约 9.6 KB（硬件指南 §5.2） | `BSP_LVGL_DRAW_BUFFER_LINES 40` → `19200 B`（`bsp_display_lvgl.c:13,93`） | 内存预算低估约 9.6 KB |
| 2 | LVGL 内部池 24 KB（硬件指南 §5.2、§10） | `CONFIG_LV_USE_CLIB_MALLOC=y`，改用系统堆（`sdkconfig.defaults`） | 预算模型完全不同，静态池说法已失效 |
| 3 | 圆角遮罩"依赖 24 KB 池可能耗尽"（`bsp_display_lvgl.c:125-127` 注释） | 同上，实际已改系统堆 | 注释过期，勿据此调池大小 |
| 4 | `docs/CHANGELOG.zh_CN.md` 历史条目称引入"NVS/PHY/3 MB factory-app 分区" | `partitions.csv` 现为 `0x7F0000`（约 7.94 MB）单 app，无 test 分区 | 历史信息，勿用于当前布局 |
| 5 | 产品规格称 BLE 5 LE | `sdkconfig.defaults` 仅启 NimBLE 单连接 peripheral | 能力一致，但"BLE 5"特性未逐项启用 |

【建议】把该表作为"每次读官方文档后的核对项"。出现冲突时以源码 + `sdkconfig` 为准，
并在本项目文档中记录，避免团队重复踩坑。

---

## 11. 本项目对 BSP 的使用约束（写进代码评审清单）

1. L4/L5/L6 代码中不得出现 `gpio_*`、`i2c_*`、`i2s_*`、`esp_lcd_*`、`ledc_*` 直接调用。
2. 不得创建第二个 ADC1 unit 或第二条 I2C0 总线。
3. 非 LVGL 任务访问 `lv_*` 必须持锁；锁失败路径不得 unlock。
4. 按键回调内只允许 `xQueueSend`。
5. 页面退出顺序固定：停 producer（有界等待）→ 持锁删 timer → 持锁删 screen → 指针置空。
6. 任何新增缓冲都要同时给出：静态占用、最大连续块需求、与 I2S/LVGL 的竞争分析。
7. 不得调用 `bsp_*_prepare_deep_sleep()` 做"可恢复"操作。
8. 不得修改 `bsp_pins.h` 之外的硬件常量；改 `bsp_pins.h` 必须同步本项目文档与实测记录。
