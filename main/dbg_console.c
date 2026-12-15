// main/dbg_console.c —— 调试命令任务。
#include "dbg_console.h"
#ifdef PASSPORT_SLEEP_PROBE
#include "dbg_sleep.h"
#endif

#include "app_input.h"
#include "app_monitor.h"
#include "dbg_capture.h"
#include "nav.h"
#include "svc_config.h"
#include "ui_kit.h"
#include "svc_power.h"
#include "svc_time.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "dbgctl";

#define CMD_MAX 24

static uint8_t s_frame_index;

static void press(app_key_t key, bool long_press)
{
    // 与真实按键一样先 PRESS 再收尾；方向键在 PRESS 生效，OK 在 CLICK 生效。
    nav_handle_key(key, APP_EV_PRESS);
    nav_handle_key(key, long_press ? APP_EV_LONG : APP_EV_CLICK);
}

static void print_status(void)
{
    const ui_page_t *page = nav_current();
    const int64_t epoch = svc_time_now();

    app_memory_t mem;
    app_monitor_sample(&mem);

    const ui_list_t *list = ui_kit_active_list();
    const int sel = (list && list->count) ? (int)list->selected : -1;

    printf("STATUS page=%s sel=%d top=%d depth=%u locked=%d power=%d frozen=%d ui_tick=%lu stdby=%lu "
           "bright=%d cfg_bright=%d "
           "auto_off=%d dim=%d tz=%d epoch=%lld free=%lu largest=%lu in_drop=%lu "
           "nvs_w=%lu nvs_noop=%lu\n",
           (page && page->id) ? page->id : "-", sel,
           (list && list->count) ? (int)list->top : -1, (unsigned)nav_depth(),
           (int)nav_is_locked(), (int)svc_power_state(),
           (int)svc_power_ui_frozen(), (unsigned long)nav_ui_ticks(),
           (unsigned long)svc_power_standby_count(),
           svc_power_applied_brightness(), svc_power_brightness(),
           svc_power_auto_off(), svc_power_dim_after(), svc_time_tz_min(), (long long)epoch,
           (unsigned long)mem.free_bytes, (unsigned long)mem.largest_bytes,
           (unsigned long)app_input_dropped(),
           (unsigned long)svc_config_write_count(),
           (unsigned long)svc_config_noop_count());
    fflush(stdout);
}

static void handle(const char *line)
{
    if (line[0] == '\0') {
        return;
    }

#ifdef PASSPORT_SLEEP_PROBE
    if (dbg_sleep_command(line)) {
        print_status();
        return;
    }
#endif
    switch (line[0]) {
    case 'u': press(APP_KEY_UP, false); break;
    case 'U': press(APP_KEY_UP, true); break;
    case 'd': press(APP_KEY_DOWN, false); break;
    case 'o': press(APP_KEY_OK, false); break;
    case 'O': press(APP_KEY_OK, true); break;
    case 'z':                     // 立即进入待机（走真实状态机路径）
        svc_power_force_standby();
        break;
    case 'c': {
        const ui_page_t *page = nav_current();
        (void)dbg_capture_frame(s_frame_index++,
                                (page && page->id) ? page->id : "unknown");
        break;
    }
    case 's': print_status(); break;
    default:
        ESP_LOGW(TAG, "未知命令 '%c'", line[0]);
        break;
    }

    // 每条命令后都打一次状态，主机脚本据此断言，不必额外再发 's'。
    if (line[0] != 's' && line[0] != 'c') {
        print_status();
    }
}

static void console_task(void *arg)
{
    (void)arg;
    char line[CMD_MAX];
    size_t used = 0;
    bool overflow = false;

    for (;;) {
        const int ch = fgetc(stdin);
        if (ch == EOF) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            line[used] = '\0';
            if (!overflow) handle(line);
            overflow = false;
            used = 0;
            continue;
        }
        if (used < sizeof(line) - 1) {
            line[used++] = (char)ch;
        } else {
            overflow = true;  // discard through newline, including any command suffix
        }
    }
}

void dbg_console_init(void)
{
    dbg_capture_init();
#ifdef PASSPORT_SLEEP_PROBE
    ESP_LOGW(TAG, "Manual probe enabled: pin / unplug / last");
#endif

    if (xTaskCreate(console_task, "dbgctl", 4096, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "调试命令任务创建失败");
        return;
    }
    ESP_LOGW(TAG, "调试命令通道就绪（u d U o O c s）——正式固件不含本模块");
}
