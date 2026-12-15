// main/dbg_capture.c —— 分带截帧实现（调试构建专用）。
#include "dbg_capture.h"

#include "bsp_display.h"
#include "bsp_display_capture.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "lvgl.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "dbgcap";

#define DBG_LCD_W   240
#define DBG_LCD_H   320
#define BAND_ROWS   40          // 与 BSP 的 LVGL 绘制缓冲行数一致
#define BAND_COUNT  (DBG_LCD_H / BAND_ROWS)
#define SLOT_BYTES  (DBG_LCD_W * BAND_ROWS * 2 + 512)

// 串口二进制帧：magic + type + 头 + 负载 + crc32。
// 与普通日志共用同一条 USB Serial/JTAG：主机侧靠 magic 与 CRC 区分。
#define PCAP_MAGIC0 'P'
#define PCAP_MAGIC1 'C'
#define PCAP_MAGIC2 'F'
#define PCAP_MAGIC3 '1'
#define PCAP_BEGIN  1
#define PCAP_AREA   2
#define PCAP_END    3

typedef struct {
    int32_t x, y, w, h;
    uint32_t len;               // 紧密排列后的字节数
} area_desc_t;

static SemaphoreHandle_t s_free;    // 槽空闲
static SemaphoreHandle_t s_ready;   // 槽有数据
static uint8_t s_slot[SLOT_BYTES];
static area_desc_t s_desc;
static bool s_inited;
static uint16_t s_dropped;

// ---------------------------------------------------------------------------
// 工具
// ---------------------------------------------------------------------------
static uint32_t crc32_of(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static void put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

// 分片写：一次 2 KB，片间让出 2 ms。
// 直接 fwrite 整块 19.2 KB 时，USB Serial/JTAG 的发送环在主机来不及排空的情况下
// 会丢字节（实测表现为第二带的块 CRC 失败）。分片 + 让出 CPU 后稳定。
#define TX_CHUNK 2048
static void send_all(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    size_t left = len;
    while (left) {
        const size_t n = (left > TX_CHUNK) ? TX_CHUNK : left;
        (void)fwrite(p, 1, n, stdout);
        (void)fflush(stdout);
        p += n;
        left -= n;
        if (left) {
            vTaskDelay(pdMS_TO_TICKS(2));
        }
    }
}

// ---------------------------------------------------------------------------
// 钩子回调：只做 bounded memcpy
// ---------------------------------------------------------------------------
static void on_area(const bsp_display_capture_area_t *area)
{
    if (xSemaphoreTake(s_free, pdMS_TO_TICKS(50)) != pdTRUE) {
        ++s_dropped;            // 槽还被上一块占着：宁可丢一块，也不阻塞渲染
        return;
    }

    const uint32_t row_bytes = (uint32_t)area->w * 2u;
    const uint32_t need = row_bytes * (uint32_t)area->h;
    if (need > sizeof(s_slot)) {
        ++s_dropped;
        xSemaphoreGive(s_free);
        return;
    }

    // stride 是"每行字节数"（LVGL 可能补齐），必须逐行拷贝，不能一次 memcpy。
    for (int32_t row = 0; row < area->h; ++row) {
        memcpy(s_slot + (size_t)row * row_bytes,
               area->pixels + (size_t)row * area->stride,
               row_bytes);
    }

    s_desc.x = area->x;
    s_desc.y = area->y;
    s_desc.w = area->w;
    s_desc.h = area->h;
    s_desc.len = need;
    xSemaphoreGive(s_ready);
}

// ---------------------------------------------------------------------------
// 发送
// ---------------------------------------------------------------------------
// 包布局（magic 之后，全部小端）：
//   BEGIN: type(1) idx(1) label_len(1) w(u16) h(u16) band(1)          + label
//   AREA : type(1) x(u16) y(u16) w(u16) h(u16) len(u32) crc32(u32)   + payload
//   END  : type(1) idx(1) areas(u16) dropped(u16)
static void send_magic(void)
{
    const uint8_t magic[4] = { PCAP_MAGIC0, PCAP_MAGIC1, PCAP_MAGIC2, PCAP_MAGIC3 };
    send_all(magic, sizeof(magic));
}

static void send_begin(uint8_t idx, const char *label)
{
    const size_t n = label ? strlen(label) : 0;
    const uint8_t len = (uint8_t)((n > 31) ? 31 : n);

    uint8_t head[8];
    head[0] = PCAP_BEGIN;
    head[1] = idx;
    head[2] = len;
    put_u16(&head[3], (uint16_t)DBG_LCD_W);
    put_u16(&head[5], (uint16_t)DBG_LCD_H);
    head[7] = BAND_ROWS;

    send_magic();
    send_all(head, sizeof(head));
    if (len) {
        send_all(label, len);
    }
}

static void send_area(void)
{
    uint8_t head[17];
    head[0] = PCAP_AREA;
    put_u16(&head[1], (uint16_t)s_desc.x);
    put_u16(&head[3], (uint16_t)s_desc.y);
    put_u16(&head[5], (uint16_t)s_desc.w);
    put_u16(&head[7], (uint16_t)s_desc.h);
    put_u32(&head[9], s_desc.len);
    put_u32(&head[13], crc32_of(s_slot, s_desc.len));

    send_magic();
    send_all(head, sizeof(head));
    send_all(s_slot, s_desc.len);
}

static void send_end(uint8_t idx, uint16_t areas, uint16_t dropped)
{
    uint8_t head[6];
    head[0] = PCAP_END;
    head[1] = idx;
    put_u16(&head[2], areas);
    put_u16(&head[4], dropped);

    send_magic();
    send_all(head, sizeof(head));
}

// ---------------------------------------------------------------------------
// 对外
// ---------------------------------------------------------------------------
void dbg_capture_init(void)
{
    if (s_inited) {
        return;
    }
    s_free = xSemaphoreCreateBinary();
    s_ready = xSemaphoreCreateBinary();
    if (!s_free || !s_ready) {
        ESP_LOGE(TAG, "信号量创建失败");
        return;
    }
    xSemaphoreGive(s_free);
    setvbuf(stdout, NULL, _IONBF, 0);   // 二进制帧不能走行缓冲

    // 关键：控制台 VFS 默认会做换行转换（LF → CRLF）。
    // 一旦负载里出现 0x0A，就会被扩成 0x0D 0x0A —— 长度与 CRC 全错，
    // 表现为"某条带必失败"。收方向也设成原样，命令按字节读即可。
    usb_serial_jtag_vfs_set_tx_line_endings(ESP_LINE_ENDINGS_LF);
    usb_serial_jtag_vfs_set_rx_line_endings(ESP_LINE_ENDINGS_LF);
    s_inited = true;
    ESP_LOGI(TAG, "截帧就绪：分带 %d 行，缓冲 %d B", BAND_ROWS, (int)sizeof(s_slot));
}

bool dbg_capture_frame(uint8_t idx, const char *label)
{
    if (!s_inited) {
        return false;
    }

    ESP_LOGW(TAG, "开始抓帧 %u (%s)", (unsigned)idx, label ? label : "-");

    // 抓帧期间屏蔽普通日志，避免文本与二进制在同一字节流里交错。
    esp_log_level_set("*", ESP_LOG_NONE);

    s_dropped = 0;
    uint16_t areas = 0;

    send_begin(idx, label);
    bsp_display_capture_begin(on_area);

    for (int band = 0; band < BAND_COUNT; ++band) {
        const int y0 = band * BAND_ROWS;
        lv_area_t area = { .x1 = 0, .y1 = y0, .x2 = DBG_LCD_W - 1, .y2 = y0 + BAND_ROWS - 1 };

        if (!bsp_lvgl_lock(200)) {
            ESP_LOGW(TAG, "加锁失败，中止抓帧");
            bsp_display_capture_end();
            esp_log_level_set("*", ESP_LOG_INFO);
            return false;
        }
        lv_obj_invalidate_area(lv_screen_active(), &area);
        bsp_lvgl_unlock();

        // 一条带通常只产生一次 flush；多等几次以兼容被拆成两块的情况。
        for (int k = 0; k < 3; ++k) {
            if (xSemaphoreTake(s_ready, pdMS_TO_TICKS(k == 0 ? 500 : 120)) != pdTRUE) {
                break;
            }
            send_area();
            ++areas;
            xSemaphoreGive(s_free);
        }
    }

    bsp_display_capture_end();
    send_end(idx, areas, s_dropped);

    esp_log_level_set("*", ESP_LOG_INFO);
    ESP_LOGW(TAG, "抓帧完成 %u：%u 块，丢弃 %u", (unsigned)idx, (unsigned)areas,
             (unsigned)s_dropped);
    return true;
}
