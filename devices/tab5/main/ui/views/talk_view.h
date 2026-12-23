#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

// Talking to her, as in a visual novel (ADR-015): the box with her words, her questions with their answers, the line you type
// in, the time and the battery, and the way to the Tab5's other applications. Over her; on the screen's task
void talk_view_create(lv_obj_t *screen);

// What of it lies over her now: rectangles of the screen that hold it, corners and all. Returns how many
#define TALK_OVER_MAX 5
int talk_view_over(lv_area_t *out);

// Whether her words are still appearing in the box. For any task
bool talk_view_saying(void);

// At every tick of her clock. Whether her words are being said
bool talk_view_tick(uint32_t now);
