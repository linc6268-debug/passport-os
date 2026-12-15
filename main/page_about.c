// main/page_about.c —— 关于设备：只显示"能自动取得、不会过期"的信息。
//
// 为什么不手写版本号：手写的版本号迟早会忘了改。这里全部来自
//   编译期宏（PASSPORT_GIT_REV 由 CMake 注入、LVGL 版本宏）、
//   IDF 运行时接口（esp_app_get_description / esp_get_idf_version / esp_flash_get_size）。
// 电量、电压、内存、输入事件仍留在诊断页，不在这里重复。
#include "page_about.h"

#include "ui_kit.h"
#include "ui_theme.h"

#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_system.h"
#include "lvgl.h"

#include <stdio.h>
#include <string.h>

#ifdef PASSPORT_SLEEP_PROBE
#define PASSPORT_VERSION "P3.2-test"
#else
#define PASSPORT_VERSION "P2.6"
#endif

// git 版本来自构建期生成的头（gen_git_rev.cmake）；编辑器/未构建时用占位。
#if defined(__has_include)
#  if __has_include("git_rev.h")
#    include "git_rev.h"
#  endif
#endif
#ifndef PASSPORT_GIT_REV
#define PASSPORT_GIT_REV "unknown"
#endif

typedef enum {
    ROW_SYSTEM = 0,
    ROW_BUILD,
    ROW_FIRMWARE,
    ROW_CHIP,
    ROW_IDF,
    ROW_LVGL,
    ROW_FLASH,
    ROW_COUNT
} about_row_t;

static const char *const ROW_NAME[ROW_COUNT] = {
    "系统", "构建", "固件", "芯片", "IDF", "图形", "Flash",
};

static ui_frame_t s_frame;
static ui_list_t s_list;
static ui_list_item_t s_items[ROW_COUNT];
static char s_value[ROW_COUNT][32];   // 固件版本串最长 32 字节，留足整串长度
static bool s_created;

static void fill_values(void)
{
    snprintf(s_value[ROW_SYSTEM], sizeof(s_value[ROW_SYSTEM]), "%s", PASSPORT_VERSION);
    // "460aca7-dirty" 有 12 个字符，右值列放不下；git 的习惯是用后缀 "*" 表示脏工作区。
    snprintf(s_value[ROW_BUILD], sizeof(s_value[ROW_BUILD]), "%s", PASSPORT_GIT_REV);
    char *dirty = strstr(s_value[ROW_BUILD], "-dirty");
    if (dirty) {
        *dirty = '*';
        dirty[1] = '\0';
    }

    const esp_app_desc_t *app = esp_app_get_description();
    snprintf(s_value[ROW_FIRMWARE], sizeof(s_value[ROW_FIRMWARE]), "%s",
             (app && app->version[0]) ? app->version : "--");

    // 目标芯片：本工程只会构建 esp32c3，但仍从 IDF 取，避免写死后对不上。
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    const char *chip_name = (chip.model == CHIP_ESP32C3) ? "ESP32-C3" : CONFIG_IDF_TARGET;
    snprintf(s_value[ROW_CHIP], sizeof(s_value[ROW_CHIP]), "%s", chip_name);

    snprintf(s_value[ROW_IDF], sizeof(s_value[ROW_IDF]), "%s", esp_get_idf_version());
    snprintf(s_value[ROW_LVGL], sizeof(s_value[ROW_LVGL]), "%d.%d.%d",
             LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH);

    uint32_t flash_size = 0;
    if (esp_flash_get_size(NULL, &flash_size) == ESP_OK && flash_size > 0) {
        snprintf(s_value[ROW_FLASH], sizeof(s_value[ROW_FLASH]), "%lu MB",
                 (unsigned long)(flash_size / (1024U * 1024U)));
    } else {
        snprintf(s_value[ROW_FLASH], sizeof(s_value[ROW_FLASH]), "--");
    }
}

static void on_create(void)
{
    if (s_created) {
        return;
    }

    fill_values();
    for (int i = 0; i < ROW_COUNT; ++i) {
        s_items[i].label = ROW_NAME[i];
        s_items[i].value = s_value[i];
    }

    ui_frame_create(&s_frame, "关于");
    ui_frame_set_hint(&s_frame, "上下翻看", "长按返回");
    ui_list_create(&s_list, s_frame.content, s_items, ROW_COUNT);
    ui_frame_load(&s_frame);
    s_created = true;
}

static void on_destroy(void)
{
    if (!s_created) {
        return;
    }
    ui_frame_destroy(&s_frame);
    memset(&s_list, 0, sizeof(s_list));
    s_created = false;
}

static void on_key(app_key_t key, app_ev_t ev)
{
    if (ev != APP_EV_PRESS) {
        return;
    }
    if (key == APP_KEY_UP) {
        ui_list_move(&s_list, -1);
    } else if (key == APP_KEY_DOWN) {
        ui_list_move(&s_list, +1);
    }
}

const ui_page_t page_about_page = {
    .id = "about",
    .on_create = on_create,
    .on_destroy = on_destroy,
    .on_key = on_key,
    .on_tick = NULL,
};
