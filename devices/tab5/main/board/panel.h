#pragma once

#include "esp_err.h"
#include "lvgl.h"

// The Tab5's 720 x 1280 panel, drawn landscape by LVGL, and its touch: up, black, its light off
esp_err_t panel_start(lv_display_t **disp);

// The panel's light fades to this, 0 to 100, from wherever it is
void panel_light(int percent);
#define PANEL_FADE_OUT_MS 600
#define PANEL_FADE_IN_MS 250

// Nothing is drawn (true), or all of it anew. On the screen's task
void panel_dark(bool dark);

// How bright it is set to be while it is on, kept over a restart; setting it lights it so
#define PANEL_BRIGHTNESS 80
int panel_brightness(void);
bool panel_set_brightness(int percent);

// Puts part of a finished picture (RGB565, pic_w x pic_h, in PSRAM) on the panel at once, without LVGL: `part` in the
// picture's own pixels, its left top corner at x, y on the screen. On the screen's task. It returns before that is done:
// that part of the picture may change again after panel_show_wait. False if it could not
bool panel_show(const uint16_t *picture, int32_t pic_w, int32_t pic_h, const lv_area_t *part, int32_t x, int32_t y);
void panel_show_wait(void);

// What panel_show did since the last time this was asked, for the remote control's /stats
typedef struct {
    uint32_t calls, px, us;     // us: waited for the last of them, after composing
} panel_shown_t;
panel_shown_t panel_shown_take(void);
