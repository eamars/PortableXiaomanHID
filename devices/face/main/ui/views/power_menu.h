#ifndef POWER_MENU_H
#define POWER_MENU_H

#include <stdbool.h>
#include "lvgl.h"

// The power button's menu (ADR-009, the Open Weapon Mount Computer's): held, the button shows it over her face, full
// screen: Settings, Restart, Power off, Cancel. Built once at start, over everything on the screen. LVGL lock held
void power_menu_create(lv_obj_t *screen);
void power_menu_show(bool show);
bool power_menu_shown(void);

#endif  // POWER_MENU_H
