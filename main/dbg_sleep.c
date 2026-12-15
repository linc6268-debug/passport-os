// Manual, one-shot experiments. This build has no other wake-source owner.
#include "dbg_sleep.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_pins.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "page_lock.h"
#include "esp_sleep.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nav.h"
#include "svc_power.h"
#include "svc_time.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned seq;
    const char *mode;
    const char *cause;
    const char *stage;
    esp_err_t err, cleanup, resume;
    int mv, level, after;
    int64_t us, wall;
} result_t;

static result_t last;
static bool pin_checked;
static uint32_t checked_standby;
static bool recovery_failed;

// Valid for one attempt in the same standby interval only.
static bool armed(void)
{
    return pin_checked && !recovery_failed && svc_power_ui_frozen() &&
           checked_standby == svc_power_standby_count();
}

static void cleanup_result(esp_err_t err)
{
    if (last.cleanup == ESP_OK) last.cleanup = err;
}

static void sleep_once(void)
{
    bool timer = false, pin = false, gpio = false;
    last.stage = "timer";
    last.err = esp_sleep_enable_timer_wakeup(10000000ULL);   // 10s：给实体键实验留足窗口
    if (last.err != ESP_OK) return;
    timer = true;
    last.stage = "pin_wake";
    last.err = gpio_wakeup_enable(BSP_BTN_GPIO, GPIO_INTR_LOW_LEVEL);
    if (last.err != ESP_OK) goto done;
    pin = true;
    last.stage = "gpio_wake";
    last.err = esp_sleep_enable_gpio_wakeup();
    if (last.err != ESP_OK) goto done;
    gpio = true;
    last.stage = "pre_sleep";
    last.level = gpio_get_level(BSP_BTN_GPIO);
    if (!last.level) {
        last.err = ESP_ERR_INVALID_STATE;
        goto done;
    }

    if (usb_serial_jtag_is_connected()) {
        last.stage = "usb";
        last.err = ESP_ERR_INVALID_STATE;
        goto done;
    }
    last.stage = "sleep";
    int64_t start_wall = svc_time_now();
    int64_t start = esp_timer_get_time();
    last.err = esp_light_sleep_start();
    last.us = esp_timer_get_time() - start;
    last.wall = svc_time_now() - start_wall;
    if (last.err == ESP_OK) {
        switch (esp_sleep_get_wakeup_cause()) {
        case ESP_SLEEP_WAKEUP_GPIO: last.cause = "gpio"; break;
        case ESP_SLEEP_WAKEUP_TIMER: last.cause = "timer"; break;
        default: last.cause = "other"; last.err = ESP_FAIL; break;
        }
    }
done:
    if (gpio) cleanup_result(esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO));
    if (pin) cleanup_result(gpio_wakeup_disable(BSP_BTN_GPIO));
    if (timer) cleanup_result(esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER));
}

static void probe(bool nap)
{
    last = (result_t){ .seq = last.seq + 1, .mode = nap ? "nap" : "pin",
        .stage = "standby", .cause = "none", .mv = -1, .level = -1, .after = -1,
        .err = ESP_ERR_INVALID_STATE, .resume = ESP_ERR_INVALID_STATE };
    bool had_pin = pin_checked;
    pin_checked = false;
    if (recovery_failed) {
        last.stage = "reboot_required";
        return;
    }
    if (!bsp_lvgl_lock(200)) return;
    const uint32_t standby = svc_power_standby_count();
    if (!nav_is_locked() || !svc_power_ui_frozen()) goto unlock;
    last.stage = "need_pin";
    if (nap && (!had_pin || checked_standby != standby)) goto unlock;
    last.stage = "usb";
    if (nap && usb_serial_jtag_is_connected()) goto unlock;
    last.stage = "busy";
    if (!dbg_maint_pause()) goto unlock;
    // STANDBY can degrade to backlight-only if the first SLPIN failed.
    last.stage = "panel";
    last.err = bsp_display_sleep(true);
    if (last.err != ESP_OK) goto release;
    last.stage = "pause";
    last.err = bsp_button_probe_begin();
    if (last.err != ESP_OK) goto release;

    last.stage = "adc";
    last.mv = bsp_button_read_mv();
    if (last.mv < BSP_BTN_MV_RELEASED_MIN) {
        last.err = ESP_ERR_INVALID_STATE;
        goto restore;
    }
    last.stage = "digital";
    // External 10k pull-up already fitted. Keep the resistor ladder unchanged.
    const gpio_config_t input = {
        .pin_bit_mask = 1ULL << BSP_BTN_GPIO,
        .mode = GPIO_MODE_INPUT,
        .intr_type = GPIO_INTR_DISABLE,
    };
    last.err = gpio_config(&input);
    if (last.err != ESP_OK) goto restore;
    vTaskDelay(pdMS_TO_TICKS(20));
    last.level = gpio_get_level(BSP_BTN_GPIO);
    if (!last.level) last.err = ESP_ERR_INVALID_STATE;
    else if (nap) sleep_once();

restore:
    last.resume = bsp_button_probe_end();
    recovery_failed = last.resume != ESP_OK || last.cleanup != ESP_OK;
    last.after = bsp_button_read_mv();
    if (last.err == ESP_OK && last.resume == ESP_OK && last.cleanup == ESP_OK)
        last.stage = "restored";
    if (strcmp(last.cause, "gpio") == 0) svc_power_probe_wake();
release:
    dbg_maint_resume();
unlock:
    bsp_lvgl_unlock();
    // Wait outside the UI lock. A held key can legitimately delay readiness.
    for (int i = 0; i < 20 && !bsp_button_probe_ready(); ++i)
        vTaskDelay(pdMS_TO_TICKS(10));
    if (!nap && !strcmp(last.stage, "restored") && bsp_button_probe_ready() &&
        last.after >= BSP_BTN_MV_RELEASED_MIN) {
        checked_standby = standby;
        pin_checked = true;
    }
}

// Keep USB-connected nap disabled even if the connection monitor is stale.
// Only this explicit command may request sleep, after sustained loss of SOF.
static void unplug_trial(void)
{
    if (!armed() || !usb_serial_jtag_is_connected()) {
        pin_checked = false;
        puts("OFFLINE refused");
        fflush(stdout);
        return;
    }
    printf("OFFLINE waiting seq=%u\n", last.seq + 1);
    fflush(stdout);
    unsigned quiet = 0;
    for (unsigned i = 0; i < 1200 && armed(); i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
        quiet = usb_serial_jtag_is_connected() ? 0 : quiet + 1;
        if (quiet < 10) continue;
        probe(true);
        if (bsp_lvgl_lock(200)) {
            if (nav_is_locked()) {
                char duration[16];
                snprintf(duration, sizeof(duration), "%lums", (unsigned long)(last.us / 1000));
                page_lock_probe_result(!strcmp(last.stage, "restored") ? last.cause : "FAIL",
                                       duration);
            }
            bsp_lvgl_unlock();
        }
        return;
    }
    pin_checked = false;
    last = (result_t){ .seq = last.seq + 1, .mode = "nap", .stage = "cancelled",
        .cause = "none", .err = ESP_ERR_TIMEOUT, .mv = -1, .level = -1, .after = -1,
        .resume = ESP_ERR_INVALID_STATE };
}

// USB test only. Simulate the held tail during a real sampler restart,
// or feed a normal press through the decoder and the app input queue.
static void simulate_key(char key, bool tail)
{
    int mv = key == 'u' || key == 'U' ? 0 : key == 'd' || key == 'D' ? 300 : 595;
    int duration = key >= 'A' && key <= 'Z' ? 720 : 120;
    pin_checked = false;
    esp_err_t err = ESP_ERR_INVALID_STATE;
    unsigned samples = 0;
    if (recovery_failed || !bsp_lvgl_lock(200)) goto report;
    if (!nav_is_locked() || !bsp_button_probe_ready() ||
        bsp_button_read_mv() < BSP_BTN_MV_RELEASED_MIN) goto unlock;
    if (tail) {
        if (!svc_power_ui_frozen()) goto unlock;
        err = bsp_button_probe_begin();
        if (err != ESP_OK) goto unlock;
    }
    bsp_button_probe_simulate(mv);
    err = tail ? bsp_button_probe_end() : ESP_OK;
    if (err != ESP_OK) recovery_failed = true;
    bsp_lvgl_unlock();
    vTaskDelay(pdMS_TO_TICKS(duration));
    samples = bsp_button_probe_simulate(-1);
    if (tail && err == ESP_OK) {
        if (bsp_lvgl_lock(200)) {
            svc_power_probe_wake();
            bsp_lvgl_unlock();
        } else err = ESP_ERR_TIMEOUT;
    }
    vTaskDelay(pdMS_TO_TICKS(320));
    goto report;
unlock:
    bsp_lvgl_unlock();
report:
    printf("SIM key=%c tail=%d mv=%d ms=%d samples=%u err=%d ready=%d\n",
           key, tail, mv, duration, samples, err, bsp_button_probe_ready());
    fflush(stdout);
}

bool dbg_sleep_command(const char *line)
{
    if (strlen(line) == 5 && (!strncmp(line, "sim-", 4) || !strncmp(line, "end-", 4)) &&
        strchr("uUdDoO", line[4])) {
        simulate_key(line[4], line[0] == 'e');
        return true;
    }
    if (!strcmp(line, "pin")) probe(false);
    else if (!strcmp(line, "unplug")) unplug_trial();
    else if (!strcmp(line, "nap")) {
        const bool eligible = armed();
        pin_checked = false;
        last = (result_t){ .seq = last.seq + 1, .mode = "nap",
            .stage = eligible ? "usb" : "need_pin", .cause = "none",
            .err = ESP_ERR_INVALID_STATE, .resume = ESP_ERR_INVALID_STATE,
            .mv = -1, .level = -1, .after = -1 };
    }
    else if (strcmp(line, "last")) return false;
    static uint32_t boot;
    if (!boot) boot = esp_random();
    printf("PROBE offline=1 window=120 boot=%08lx seq=%u mode=%s stage=%s err=%d cleanup=%d resume=%d "
           "mv=%d level=%d after=%d cause=%s us=%lld wall=%lld ready=%d armed=%d\n",
           (unsigned long)boot, last.seq, last.mode ? last.mode : "-", last.stage ? last.stage : "-",
           last.err, last.cleanup, last.resume, last.mv, last.level, last.after,
           last.cause ? last.cause : "-", (long long)last.us, (long long)last.wall,
           bsp_button_probe_ready(), armed());
    fflush(stdout);
    return true;
}
