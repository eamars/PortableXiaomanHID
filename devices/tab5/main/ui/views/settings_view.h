#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

// Her settings beside her, who stays in view: what you pick shows on her at once (ADR-015). Built from the settings' table
// (settings.h), a tab for each of its pages; a choice, a typed setting or a question opens in place of the rows. By finger, or
// by the arrows, Enter and Esc. On the screen's task

// `shown`: they came (true) and take the place of what else is there, or went
void settings_view_create(lv_obj_t *screen, void (*shown)(bool on));

void settings_view_open(void);
bool settings_view_shown(void);
void settings_view_key(uint32_t key);

// Where they are
lv_obj_t *settings_view_panel(void);
