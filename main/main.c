// main/main.c —— Passport OS 入口（P3.1：可逆待机基础）。
//
// 责任边界：
//   - 初始化顺序编排；
//   - 低频维护任务（电量 I2C 轮询 + 堆日志）；
//   - 把输入事件交给 nav，不再直接调用任何页面函数。
//
// 线程模型：
//   输入回调运行在 app_input 任务里，只调用 nav_handle_key()——它自己取 LVGL 锁，
//   并把整条 on_key 链路包在同一个临界区里。页面与 ui_kit 都不加锁。
//   维护任务完全不动 UI，只读 I2C 与 heap_caps。
//
// 初始化顺序（依据 docs/phase0/03_BOOT_FLOW.md）：
//   I2C -> Display -> LVGL -> nav(根页=菜单) -> 输入队列/任务 -> 按键 -> 电量(延迟)
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"

#include "app_input.h"
#include "app_monitor.h"
#include "app_power.h"
#include "nav.h"
#include "nav_core.h"
#ifdef PASSPORT_DEBUG_TOOLS
#include "dbg_console.h"
#endif

#include "page_lock.h"
#include "page_menu.h"
#include "svc_config.h"
#include "svc_power.h"
#include "svc_time.h"
#include "ui_list_math.h"

#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdbool.h>

static const char *TAG = "main";


// 加锁超时：200ms 足够 LVGL 完成一帧；超时则放弃本次 UI 操作。
#define UI_LOCK_TIMEOUT_MS 200

// 维护任务：电量轮询 + 堆日志共用一条低频任务，不单独为每个功能开任务。
// 设计依据：
//   栈 3072 —— 调用链为 bsp_battery_*（I2C 事务，约 200B）+ snprintf；
//   优先级 3 —— 低于 app_input(5)，保证按键响应不被电量轮询抢占；
//   周期 10 s —— CW2017 的 SOC 本身就是慢变量，1 s 轮询没有信息增量。
//   UI 不在本任务里更新：页面各自在 1 Hz on_tick 里读缓存。
#define MAINT_TASK_STACK 3072
#define MAINT_TASK_PRIO 3
#define MAINT_FIRST_DELAY_MS 2000   // 先让首帧显示出来，再做可能阻塞 5s 的电量初始化
#define MAINT_PERIOD_MS 10000

static bool ui_lock(void)
{
    return bsp_lvgl_lock(UI_LOCK_TIMEOUT_MS);
}

static const char *reset_reason_name(esp_reset_reason_t reason)
{
    switch (reason) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_SW:        return "SW";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    default:                return "OTHER";
    }
}

// 业务输入回调：运行在 app_input 任务。
// 页面路由与 UI 更新都在 nav_handle_key 的临界区内完成，这里只补一条日志。
static void on_input(app_key_t key, app_ev_t ev, uint32_t seq, uint32_t dropped)
{
    nav_handle_key(key, ev);

    const ui_page_t *page = nav_current();
    ESP_LOGI(TAG, "key=%s ev=%s seq=%lu dropped=%lu page=%s depth=%u",
             app_input_key_name(key), app_input_ev_name(ev),
             (unsigned long)seq, (unsigned long)dropped,
             page && page->id ? page->id : "-", (unsigned)nav_depth());
}

// 低频维护：只读 I2C 与堆，不触碰 UI。
// 页面的电量/堆显示由各自的 on_tick 从缓存与 heap_caps 读取。
#ifdef PASSPORT_SLEEP_PROBE
#include "dbg_sleep.h"
#include "freertos/semphr.h"
static SemaphoreHandle_t s_maint_lock;

bool dbg_maint_pause(void)
{
    return s_maint_lock && xSemaphoreTake(s_maint_lock, 0) == pdTRUE;
}

void dbg_maint_resume(void)
{
    xSemaphoreGive(s_maint_lock);
}
#endif

static void maint_task(void *arg)
{
    (void)arg;

    vTaskDelay(pdMS_TO_TICKS(MAINT_FIRST_DELAY_MS));
#ifdef PASSPORT_SLEEP_PROBE
    xSemaphoreTake(s_maint_lock, portMAX_DELAY);
#endif
    (void)app_power_init();     // 可能阻塞至 5s；此时首帧已显示
    app_power_poll();

    // STANDBY（熄屏）时降频后台活动，但不改任务节奏（仍 10s 一拍）：
    //   · 内存采样/日志跳过（纯诊断信息，亮屏时补上）；
    //   · 电量轮询降到 60s 一次（I2C 唤醒 CW2017 是有代价的）；
    //   · svc_time_tick 始终跑——它内部是小时级落盘判断，屏幕停了时间不能停。
    uint32_t slow = 0;
    for (;;) {
        if (!svc_power_ui_frozen()) {
            app_memory_t mem;
            app_monitor_sample(&mem);
            app_monitor_log(&mem);
        }
        svc_time_tick();        // 到周期才落盘，未校时时是空操作

#ifdef PASSPORT_SLEEP_PROBE
        dbg_maint_resume();
#endif
        vTaskDelay(pdMS_TO_TICKS(MAINT_PERIOD_MS));
#ifdef PASSPORT_SLEEP_PROBE
        xSemaphoreTake(s_maint_lock, portMAX_DELAY);
#endif
        ++slow;
        if (!svc_power_ui_frozen() || (slow % 6u) == 0u) {
            app_power_poll();
        }
    }
}

void app_main(void)
{
#ifdef PASSPORT_SLEEP_PROBE
    ESP_LOGI(TAG, "===== Passport OS P3.2-test =====");
#else
    ESP_LOGI(TAG, "===== Passport OS P3.1 =====");
#endif
    ESP_LOGI(TAG, "build %s %s, idf %s", __DATE__, __TIME__, esp_get_idf_version());
    ESP_LOGI(TAG, "reset=%s wake=%d",
             reset_reason_name(esp_reset_reason()),
             (int)esp_sleep_get_wakeup_cause());

    // 纯逻辑模块没有独立测试工程，改为每次开机自检一次（微秒级）。
    ESP_LOGI(TAG, "ui_list_math 自检: %s", ui_list_math_selftest() ? "PASS" : "FAIL");
    ESP_LOGI(TAG, "nav_core 自检:    %s", nav_core_selftest() ? "PASS" : "FAIL");

    // ---- 配置：NVS。失败只降级为"仅内存"，不阻止启动、不擦分区 ----
    const esp_err_t cfg_err = svc_config_init();
    ESP_LOGI(TAG, "svc_time 自检:    %s", svc_time_selftest() ? "PASS" : "FAIL");

    // ---- I2C：软依赖。失败只影响电量/音频，不阻止启动 ----
    const esp_err_t i2c_err = bsp_i2c_init();
    if (i2c_err != ESP_OK) {
        ESP_LOGE(TAG, "I2C 初始化失败：%s（电量将不可用）", esp_err_to_name(i2c_err));
    } else {
        (void)bsp_i2c_scan();
    }

    // ---- 显示与 LVGL：硬依赖 ----
    if (bsp_display_init() != ESP_OK) {
        ESP_LOGE(TAG, "显示初始化失败，检查 SPI: MOSI=%d SCLK=%d CS=%d DC=%d BL=%d",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }
    if (!bsp_lvgl_init()) {
        ESP_LOGE(TAG, "LVGL 初始化失败");
        return;
    }
    // 亮度由 svc_power 从配置读取并应用（不再硬编码 100）

    // ---- 时间服务：应用时区并从配置恢复；未校时则显示 --:-- ----
    const bool time_set = svc_time_init();

    // ---- 电源：读配置亮度并点亮 ----
    svc_power_init();

    // ---- 导航：根页 = 菜单（P2.6 后取消桌面层），锁屏页单独注册 ----
    // 解锁就回根页（菜单），不再需要"解锁后目标页"这个概念。
    // 待机回调 = 锁屏：熄屏/面板睡眠之前先锁，顺序不能反。
    if (ui_lock()) {
        svc_power_set_standby_cb(nav_lock);
        nav_set_lock_page(&page_lock_page);
        nav_start(&page_menu_page);
        bsp_lvgl_unlock();
    } else {
        ESP_LOGE(TAG, "根页创建时无法获取 LVGL 锁");
        return;
    }

    // ---- 输入队列 + 按键（页面已存在，可安全分发）----
    const esp_err_t input_err = app_input_init(on_input);
    if (input_err != ESP_OK) {
        ESP_LOGE(TAG, "输入队列初始化失败：%s", esp_err_to_name(input_err));
    } else {
        const esp_err_t btn_err = bsp_button_init(app_input_bsp_callback, NULL);
        if (btn_err != ESP_OK) {
            ESP_LOGE(TAG, "按键初始化失败：%s", esp_err_to_name(btn_err));
        } else {
            app_input_set_ready(true);
        }
    }

#ifdef PASSPORT_SLEEP_PROBE
    s_maint_lock = xSemaphoreCreateMutex();
    if (!s_maint_lock) {
        ESP_LOGE(TAG, "No maintenance mutex, debug probe disabled");
        return;
    }
#endif
    if (xTaskCreate(maint_task, "app_maint", MAINT_TASK_STACK, NULL,
                    MAINT_TASK_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "维护任务创建失败（栈 %d）", MAINT_TASK_STACK);
    }

#ifdef PASSPORT_DEBUG_TOOLS
    dbg_console_init();
#endif

    ESP_LOGI(TAG, "就绪：root=%s 输入=%s 配置=%s 时间=%s 电量=异步初始化中",
             page_menu_page.id, input_err == ESP_OK ? "OK" : "FAIL",
             cfg_err == ESP_OK ? "NVS" : "RAM-only", time_set ? "已校时" : "未校时");
}
