// main/app_input.h —— 按键事件队列（L4 输入管理的最小雏形）。
//
// 分工：
//   BSP 按键回调（esp_timer 任务）只做过滤 + 入队；
//   本模块的 app_input 任务按序取出事件并调用业务回调。
// 这样 LVGL 操作与耗时逻辑都不在按键回调里执行，符合官方运行时约束。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

// bsp_button.h 的 bsp_btn_t/bsp_btn_ev_t 需要暴露给调用方注册回调。
#include "bsp_button.h"

// 按键索引与 BSP 的 bsp_btn_t 一一对应（UP=0, DOWN=1, OK=2）。
typedef enum {
    APP_KEY_UP = 0,
    APP_KEY_DOWN,
    APP_KEY_OK,
    APP_KEY_COUNT
} app_key_t;

// 按键语义（采用"边沿"模型，与 Muse 产品固件一致，不用 iot_button 的 CLICK 抽象）：
//   PRESS  —— 按下即发，方向键靠它立即移动，物理按下后约 40ms（BSP 确认时间）；
//   LONG   —— 按住达阈值（500ms）后发，此时不会再有 CLICK；
//   CLICK  —— 松开时发，仅当这一轮没有触发过 LONG；物理松开后约 60ms。
// 为什么不用组件发的 CLICK：那个事件要等 short_press_time（180ms）做双击确认，
// 本项目不用双击，等于每次单击白等。上面三个事件 BSP 都已经给出，自己组合即可。
typedef enum {
    APP_EV_PRESS = 0,
    APP_EV_CLICK,
    APP_EV_LONG
} app_ev_t;

// 业务回调。运行在 app_input 任务上下文，由调用方（nav）负责加锁，
// 不得在本回调里阻塞等待 I2C/音频等慢设备。
typedef void (*app_input_handler_t)(app_key_t key, app_ev_t ev,
                                    uint32_t seq, uint32_t dropped);

// 创建队列与任务。handler 不得为空。成功后可重复调用（返回 ESP_OK 不再重复创建）。
esp_err_t app_input_init(app_input_handler_t handler);

// UI 建好之后置 true，才开始向业务层分发。false 期间到达的事件被丢弃。
void app_input_set_ready(bool ready);

// 队列满导致的累计丢弃数（自启动起单调递增）。
uint32_t app_input_dropped(void);

const char *app_input_key_name(app_key_t key);
const char *app_input_ev_name(app_ev_t ev);

// 直接注册给 bsp_button_init() 的回调（签名与 bsp_btn_cb_t 一致）。
void app_input_bsp_callback(bsp_btn_t btn, bsp_btn_ev_t ev, void *user);
