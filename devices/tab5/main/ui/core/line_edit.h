#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lvgl.h"

// One line of text you type in: a cursor in it, and a text longer than the line moves along with the cursor. On the screen's
// task
typedef struct {
    char *text;                     // the caller's
    size_t max;                     // the bytes it may take, its end not counted
    size_t at;                      // where the cursor is
    bool secret;                    // shown as dots
    const lv_font_t *font;
    lv_obj_t *view, *before, *middle, *after, *cursor;      // `view` is the caller's to place and to make as wide as it is seen
    lv_timer_t *blink;
    int32_t from;                   // how far a long text is moved to the left
} line_edit_t;

#define LINE_EDIT_MAX 1200          // the most `max` can be
#define LINE_EDIT_CURSOR_W 3

void line_edit_create(line_edit_t *l, lv_obj_t *parent, const lv_font_t *font, lv_color_t colour, char *text, size_t max);

// After the text or the view's width changed. `middle`: words not in the text yet, shown at the cursor, underlined ("": none)
void line_edit_show(line_edit_t *l, const char *middle);

// Words where the cursor is; false, and nothing changed, if they do not fit
bool line_edit_insert(line_edit_t *l, const char *words);

// Backspace, delete, the left and right arrows; false if the key is none of them
bool line_edit_key(line_edit_t *l, uint32_t key);
