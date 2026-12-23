#pragma once

#include <stddef.h>

#include "lvgl.h"

// Words that come letter by letter, in a few lines: only the new letters are drawn, not the lines again. When a line more
// than fits is begun, they move up by one. Chinese and English; a line does not start with a closing mark (。，！) nor end
// with an opening one

// `rows`: the lines it has room for; 0: as high as its text
lv_obj_t *words_create(lv_obj_t *parent, const lv_font_t *font, lv_color_t colour, int32_t width, int rows);

// The text there is and how much of it shows, in bytes. The text stays the caller's, and may have grown since the last
// time (or be another: `fresh`). `rows_under`: lines kept free under it
void words_show(lv_obj_t *words, const char *text, size_t n, size_t shown, bool fresh, int rows_under);

// The width of the text's first n bytes in one line, a space at its end counted too
int32_t words_width(const lv_font_t *font, const char *text, size_t n);

// Where the line after the last one shown begins, from the top of it
int32_t words_bottom(lv_obj_t *words);
