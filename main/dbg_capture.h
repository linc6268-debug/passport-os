// main/dbg_capture.h —— 低内存真机截帧（仅调试构建编译）。
//
// 为什么不是"申请一块 240x320x2 = 153,600 B 的帧缓冲"：
//   本机最大连续块只有约 112 KB，申请必失败。BSP 的截帧钩子正好按
//   **flush 区域**回调（含坐标与 stride），因此改成"分带重绘 + 逐块发送"：
//   每次只失效 40 行（= LVGL 单次 flush 的高度），拿到该带像素立刻走串口，
//   再用同一块 19.2 KB 缓冲接下一带。整屏 8 带，全程常驻内存只有这一块。
//
// 线程规则：
//   - 钩子回调在 LVGL 渲染任务里跑，只做 bounded memcpy（最多等 50 ms 的空闲槽），
//     绝不写串口、不取 LVGL 锁；
//   - 发送在调用本模块的任务（调试命令任务）里完成，串口慢也只卡它自己。
#pragma once

#include <stdbool.h>
#include <stdint.h>

// 初始化同步量与缓冲区。必须在 LVGL 起来之后调用一次。
void dbg_capture_init(void);

// 抓一帧并立即通过串口发出（阻塞到发完，整帧约 14 s @115200）。
// idx 用于主机侧排序，label 是页面名（写进 FRAME_BEGIN，便于文件命名）。
// 返回 false 表示加锁失败或未初始化。
bool dbg_capture_frame(uint8_t idx, const char *label);
