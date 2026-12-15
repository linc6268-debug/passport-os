// main/svc_power.h —— 屏幕与背光状态管理（不含 CPU 休眠）。
//
// 与 `app_power` 的分工：
//   app_power —— 电池：SOC、电压、缓存与轮询；
//   svc_power —— 屏幕：用户活动、背光亮度、暗屏/熄屏、唤醒事件消费。
//
// 四个概念必须分开，不能混成一个变量：
//   锁屏 —— 交互限制（由 nav 的页面体现，本模块只在熄屏时请求一次）；
//   暗屏 —— 背光降到 DIM 百分比，页面照常运行；
//   熄屏 —— 背光归零，LVGL 仍在跑，页面不变；
//   休眠 —— CPU/系统低功耗。**本阶段不做**，因此"熄屏"不等于"省电"。
//
// 时间基准：空闲时长一律用单调时钟（svc_time_monotonic_ms），
// 不能用日历时间——校时会让时间跳变，进而误触发暗屏/熄屏。
//
// P2.5：亮度与自动熄屏改由配置驱动，并提供"预览/提交/恢复"三个入口，
// 供设置页做实时预览（预览不写 NVS，确认才落盘）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app_input.h"   // app_key_t / app_ev_t

// svc_power_tick() 的返回值，供 nav 决定是否进入锁屏。
#define SVC_POWER_EV_DIM  0x01u
#define SVC_POWER_EV_OFF  0x02u
#define SVC_POWER_EV_WAKE 0x04u

// 暗屏时的背光百分比。固定值，不单独配置——它只是"变暗"，不是用户可调的量。
#define SVC_POWER_DIM_PERCENT 10

typedef enum {
    SVC_POWER_ACTIVE = 0,   // 正常亮度
    SVC_POWER_DIM,          // 暗屏（背光 10%，UI 照常）
    SVC_POWER_OFF,          // STANDBY：背光 0 + 面板 Sleep In + UI 暂停（CPU 仍在跑）
} svc_power_state_t;

// 读取配置（亮度、自动熄屏）并点亮屏幕。启动时调用一次（需在 LVGL 之后）。
void svc_power_init(void);

// 1 Hz 调用一次，由 nav 的心跳驱动，不新建任务/定时器。
// 返回本拍发生的状态变化位（可为 0）。自动熄屏为"永不"时恒返回 0。
uint32_t svc_power_tick(void);

// UI 是否已被暂停（STANDBY）。为 true 时 nav 心跳跳过页面/状态栏刷新，
// app_maint 降频后台工作；这是"屏幕停止刷新 ≠ 系统停止"的分界。
bool svc_power_ui_frozen(void);

// 强制立即进入待机（与"空闲到时"走完全相同的状态机路径）。
// **仅供调试命令与回归测试驱动**，产品逻辑不调用；自动熄屏为"永不"时无动作。
void svc_power_force_standby(void);

// 进入待机的累计次数。用于验证可逆性/幂等性（每次入睡 +1，唤醒不变）。
uint32_t svc_power_standby_count(void);

// 注册"进入待机"回调（nav 用来锁屏）。必须在**面板睡眠之前**执行，
// 否则会出现"屏幕已熄但还没锁屏"的窗口（SLPIN 自带 100ms 等待）。
// 回调在内部持 LVGL 锁后调用，因此回调实现不需要再加锁。
void svc_power_set_standby_cb(void (*cb)(void));

// 输入过滤：返回 true 表示该事件应被吞掉（不进入页面路由）。
//
// 两种状态刻意不同：
//   熄屏（OFF）—— 第一次按压**只亮屏**，整轮事件（PRESS + 随后的 CLICK/LONG）全部吞掉。
//                 第二次按键才交给页面（锁屏会把它当成"解锁"）。
//   暗屏（DIM）—— 亮屏并**照常执行**该键动作，不吞。
bool svc_power_filter_input(app_key_t key, app_ev_t ev);

svc_power_state_t svc_power_state(void);

// **配置里**的亮度百分比（持久值）。设置页确认后它才变。
int svc_power_brightness(void);

// **当前真正打到背光上**的亮度。设置页预览期间它与配置值不同，
// 界面显示"当前值"必须用这个，否则调档时数字不会跟着动。
int svc_power_applied_brightness(void);

// 当前自动熄屏秒数；0 = 永不。
int svc_power_auto_off(void);

// 当前推导出的暗屏时刻（秒）= auto_off × 2/3；0 表示不暗屏（熄屏为"永不"时）。
// 供调试断言与将来设置页显示"提前多久变暗"使用。
int svc_power_dim_after(void);

// 设置页的实时预览：只改背光，不写 NVS。值被夹到 10–100。
void svc_power_preview_brightness(int percent);

// 设置页确认：应用并落盘（值未变化时不产生 Flash 写入）。
void svc_power_commit_brightness(int percent);

// 取消预览 / 离开设置页：回到配置里的亮度。幂等，可重复调用。
void svc_power_restore_brightness(void);

// 自动熄屏同样支持"预览 / 提交 / 恢复"：设置页就地调值时只改运行时值，
// 确认才写 NVS。0 = 永不。
void svc_power_preview_auto_off(int seconds);
void svc_power_commit_auto_off(int seconds);
void svc_power_restore_auto_off(void);

#ifdef PASSPORT_SLEEP_PROBE
void svc_power_probe_wake(void);
#endif
