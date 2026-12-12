#ifndef QUESTION_CARD_H
#define QUESTION_CARD_H

#include "lvgl.h"

// Her questions on the screen (ADR-010): a card over her face, on its own plane, with her question and its answers
// as buttons (a tap answers it), or where to type an answer. One at a time, in the order asked; it waits behind the
// menu and her settings. Built once at start, under the menu and the settings; LVGL's lock held
void question_card_create(lv_obj_t *screen);

#endif  // QUESTION_CARD_H
