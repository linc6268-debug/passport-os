// main/dbg_console.h —— 串口调试命令通道（仅调试构建编译）。
//
// 目的：让电脑端可以**驱动**设备并把状态读回来，从而把 P2.6 的自动化测试与
// 截图做成可重复执行的流程，而不是每次临时改 main.c 塞测试任务。
//
// 命令（一行一条，UTF-8/ASCII，换行结束）：
//   u  上键单击（PRESS+CLICK）      U  上键长按（PRESS+LONG）
//   d  下键单击                     o  确定单击
//   O  确定长按
//   c  抓一帧（当前页面，label 自动取页面 id）
//   s  打印一行 STATUS（机器可读）
//
// 正式固件不编译本文件（见 main/CMakeLists.txt 的 PASSPORT_DEBUG_TOOLS）。
#pragma once

void dbg_console_init(void);
