#pragma once

#include "esp_err.h"
#include "lvgl.h"

// The Tab5's 720 x 1280 panel, drawn landscape by LVGL, and its touch: up, black, its light off
esp_err_t panel_start(lv_display_t **disp);

// The panel's light, 0 to 100
void panel_light(int percent);
