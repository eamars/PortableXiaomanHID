#pragma once

#include <stdbool.h>

#include "lvgl.h"

// The green dot in the screen's top right corner, over every page, while the camera is on, and long enough to be seen. For
// any task but the screen's; false if it could not be shown
bool camera_dot(bool on);

// Its rectangle while it shows, for what is drawn past LVGL. On the screen's task
bool camera_dot_over(lv_area_t *out);
