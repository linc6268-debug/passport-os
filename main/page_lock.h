// main/page_lock.h —— 锁屏页。
#pragma once

#include "ui_page.h"

extern const ui_page_t page_lock_page;

#ifdef PASSPORT_SLEEP_PROBE
void page_lock_probe_result(const char *source, const char *duration);
#endif
