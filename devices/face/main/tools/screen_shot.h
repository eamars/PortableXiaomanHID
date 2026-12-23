#ifndef SCREEN_SHOT_H
#define SCREEN_SHOT_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

// Rows y0..y0 + buf's height - 1 of the screen as LVGL draws it, rendered into buf (RGB565, the screen's width): a band
// at a time, so a picture of the screen needs no buffer the size of the screen. With LVGL's lock held
bool screen_shot_band(lv_draw_buf_t *buf, int32_t y0);

#endif  // SCREEN_SHOT_H
