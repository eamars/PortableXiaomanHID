#pragma once

#include <stdbool.h>

#include "lvgl.h"

// Her on the Tab5's screen: on its left, the scene behind her. On the screen's task, once girl_load has read her. False if
// her pack is not made for the Tab5
bool her_view_create(void);

// The scene and her as they are now, dimmed, for a page over them; NULL without room for it
const lv_image_dsc_t *her_view_dimmed(void);
