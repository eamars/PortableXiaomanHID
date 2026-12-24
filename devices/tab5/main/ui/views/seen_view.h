#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

// What she sees through the camera, at the top right under the clock: the very picture her engine is given. It stays while
// she answers and is read, until somebody writes to her again or the screen goes dark
void seen_view_create(lv_obj_t *screen);

// For any task
void seen_view_show(const uint8_t *jpeg, size_t size);
void seen_view_end(void);

// Now and then, on the screen's task. `room`: nothing else is in its place
void seen_view_tick(bool room);

// It, for what is drawn past LVGL
lv_obj_t *seen_view_area(void);
