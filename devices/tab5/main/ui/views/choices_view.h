#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"
#include "questions.h"

// The answers to a question of hers, above the box that asks it (ADR-015). Her own pick is outlined, and its time runs out under
// it: it stands if nobody answers. A finger picks one, or the up and down arrows and Enter. On the screen's task

// `picked`: one was picked, in its words
void choices_view_create(lv_obj_t *screen, void (*picked)(const char *answer));

// This question's answers from now on; NULL: none
void choices_view_show(const question_t *q);

// A key typed while the line you type in is empty. False: it is not for the choices
bool choices_view_key(uint32_t key);

// Where they are, while there are any
lv_obj_t *choices_view_area(void);

// Whether an answer fits into its place
bool choices_view_fits(const char *answer);
