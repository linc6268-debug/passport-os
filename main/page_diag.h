// main/page_diag.h —— 硬件诊断页（挂在导航里的一个普通页面）。
//
// 对外只暴露页面描述符：导航层通过 ui_page_t 调用它，
// 页面内部的创建/销毁/按键/刷新都封装在 .c 里。
#pragma once

#include "ui_page.h"

extern const ui_page_t page_diag_page;
