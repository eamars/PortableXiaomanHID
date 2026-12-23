#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

// Chinese in the line you type in (ADR-015): the letters are pinyin until picked, and a bar above the line shows what they can
// mean. Space takes the first, 1 to 5 the others, the left and right arrows more of them, Enter the letters as typed, Esc
// none. On the screen's task

// `insert`: words for the line, where its cursor is. `changed`: what is being typed looks different
void chinese_view_create(lv_obj_t *screen, void (*insert)(const char *words), void (*changed)(void));

// A key typed while the line takes Chinese. False: it is the line's own
bool chinese_view_key(uint32_t key);

// To English and back; what was being typed goes into the line as its letters
void chinese_view_switch(void);

// The bar, while it is there
lv_obj_t *chinese_view_bar(void);
