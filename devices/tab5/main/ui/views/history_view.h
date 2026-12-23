#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

// Everything said, over the screen (ADR-015): both sides, her thinking, her tools, what happened to her. On the screen's
// task
void history_view_create(lv_obj_t *screen);
void history_view_open(void);
bool history_view_shown(void);
void history_view_key(uint32_t key);
// New lines join it while it is open
void history_view_tick(void);
