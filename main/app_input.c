// main/app_input.c
#include "app_input.h"

#include "bsp_button.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "input";

// 设计依据：
//   队列 12 项 —— 边沿模型下一次按键最多产生 2 个事件（PRESS + CLICK），
//   12 项可吸收 6 次连点期间的 UI 卡顿；再大只是延迟暴露问题，不增加吞吐。
//   任务栈 3072 —— 调用链最深为 lv_label_set_text_fmt（vsnprintf 约 1KB）+ LVGL 锁；
//   3072 留约 50% 余量，实测后可下调。
#define APP_INPUT_QUEUE_LEN 12
#define APP_INPUT_TASK_STACK 3072
#define APP_INPUT_TASK_PRIO 5

typedef struct {
    uint8_t key;    // app_key_t
    uint8_t ev;     // app_ev_t
} input_event_t;

static QueueHandle_t s_queue;
static TaskHandle_t s_task;
static app_input_handler_t s_handler;
static volatile bool s_ready;

// s_seq 只在 input 任务里自增；s_dropped 只在按键回调（esp_timer 任务）里自增，
// 单核 C3 上都是单写者，读取方可能读到略旧的值，对统计无影响。
static uint32_t s_seq;
static volatile uint32_t s_dropped;

static const char *KEY_NAME[APP_KEY_COUNT] = { "上", "下", "确定" };

// 本轮按压是否已经触发过长按。全部读写都在按键回调（同一个 esp_timer 任务）里，
// 与 s_dropped 一样不需要额外同步。
static bool s_long_fired[APP_KEY_COUNT];

// BSP 枚举顺序必须与本模块一致，否则键位会错乱；编译期兜底。
_Static_assert((int)BSP_BTN_UP == (int)APP_KEY_UP, "BSP/APP key order mismatch");
_Static_assert((int)BSP_BTN_DOWN == (int)APP_KEY_DOWN, "BSP/APP key order mismatch");
_Static_assert((int)BSP_BTN_OK == (int)APP_KEY_OK, "BSP/APP key order mismatch");

// 按键回调：运行在 button 组件使用的共享 esp_timer 任务，只允许入队并立即返回。
//
// 这里把 BSP 的五个事件压缩成三个语义（见 app_input.h）：
//   PRESS   -> APP_EV_PRESS（清掉长按标记）
//   LONG    -> APP_EV_LONG（置长按标记，因此松开时不再补 CLICK）
//   RELEASE -> 未长按过则补一个 APP_EV_CLICK
//   CLICK / DOUBLE 由 BSP 转来，但不再使用：组件的 CLICK 要等 180ms 双击窗口。
static void on_bsp_key(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    if ((int)btn < 0 || (int)btn >= (int)APP_KEY_COUNT) return;

    app_ev_t out;
    switch (ev) {
    case BSP_BTN_PRESS:
        s_long_fired[btn] = false;
        out = APP_EV_PRESS;
        break;
    case BSP_BTN_LONG:
        s_long_fired[btn] = true;
        out = APP_EV_LONG;
        break;
    case BSP_BTN_RELEASE:
        if (s_long_fired[btn]) {
            s_long_fired[btn] = false;
            return;                     // 长按已在按住期间上报，松开不再算单击
        }
        out = APP_EV_CLICK;
        break;
    default:
        return;                         // BSP_BTN_CLICK / DOUBLE / 其他一律忽略
    }

    const input_event_t item = {
        .key = (uint8_t)btn,
        .ev = (uint8_t)out,
    };
    if (!s_queue || xQueueSend(s_queue, &item, 0) != pdTRUE) {
        ++s_dropped;   // 队列满：记录丢弃，绝不阻塞按键回调
    }
}

static void input_task(void *arg)
{
    (void)arg;
    for (;;) {
        input_event_t item;
        if (xQueueReceive(s_queue, &item, portMAX_DELAY) != pdTRUE) continue;
        if (!s_ready) continue;          // UI 尚未就绪：丢弃，不向业务层分发

        const app_key_t key = (app_key_t)item.key;
        const app_ev_t ev = (app_ev_t)item.ev;
        ++s_seq;
        if (s_handler) s_handler(key, ev, s_seq, s_dropped);
    }
}

esp_err_t app_input_init(app_input_handler_t handler)
{
    if (!handler) return ESP_ERR_INVALID_ARG;
    if (s_task) {
        s_handler = handler;
        return ESP_OK;
    }

    s_handler = handler;
    s_queue = xQueueCreate(APP_INPUT_QUEUE_LEN, sizeof(input_event_t));
    if (!s_queue) {
        ESP_LOGE(TAG, "队列创建失败（%d 项）", APP_INPUT_QUEUE_LEN);
        return ESP_ERR_NO_MEM;
    }

    if (xTaskCreate(input_task, "app_input", APP_INPUT_TASK_STACK, NULL,
                    APP_INPUT_TASK_PRIO, &s_task) != pdPASS) {
        ESP_LOGE(TAG, "任务创建失败（栈 %d）", APP_INPUT_TASK_STACK);
        vQueueDelete(s_queue);
        s_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "就绪：队列 %d 项，任务栈 %d B，优先级 %d",
             APP_INPUT_QUEUE_LEN, APP_INPUT_TASK_STACK, APP_INPUT_TASK_PRIO);
    return ESP_OK;
}

void app_input_set_ready(bool ready)
{
    s_ready = ready;
    if (ready) ESP_LOGI(TAG, "业务输入已使能");
}

uint32_t app_input_dropped(void)
{
    return s_dropped;
}

const char *app_input_key_name(app_key_t key)
{
    if ((int)key < 0 || (int)key >= (int)APP_KEY_COUNT) return "?";
    return KEY_NAME[key];
}

const char *app_input_ev_name(app_ev_t ev)
{
    switch (ev) {
    case APP_EV_PRESS: return "按下";
    case APP_EV_LONG:  return "长按";
    default:           return "单击";
    }
}

// 供 main 注册给 BSP 的回调指针（避免在 main 里直接引用 static 函数）。
void app_input_bsp_callback(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    on_bsp_key(btn, ev, user);
}
