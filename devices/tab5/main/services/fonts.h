#pragma once

#include <stdbool.h>

#include "esp_http_server.h"
#include "lvgl.h"

// The fonts of the Tab5's screens, Chinese and English, from the card (xiaoman/fonts/text_<size>.bin, made by
// tools/fonts/make_tab5_fonts.py) into memory

typedef enum { TEXT_30, TEXT_26, TEXT_22, TEXT_SIZES } text_size_t;

// At start, before the screen's views. False if one is missing
bool fonts_load(void);
const lv_font_t *font(text_size_t size);

// POST /font?name=text_30: the body is one, for the card; used from the next start
esp_err_t font_post(httpd_req_t *req);
