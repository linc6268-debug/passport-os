#pragma once
#include <stdbool.h>

bool dbg_maint_pause(void);
void dbg_maint_resume(void);
bool dbg_sleep_command(const char *line);
