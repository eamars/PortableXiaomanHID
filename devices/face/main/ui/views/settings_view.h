#ifndef SETTINGS_VIEW_H
#define SETTINGS_VIEW_H

#include <stdbool.h>
#include "lvgl.h"

// Her settings on the device (ADR-009): the Open Weapon Mount Computer's settings pages, built from the one table of
// her settings (settings.h), over her face, opened from the power button's menu; the hub's Back closes them. LVGL
// lock held
void settings_view_create(lv_obj_t *screen);
void settings_view_show(bool show);
// The Wi-Fi set-up's QR code. Offered (at a start with no network), the settings close by themselves once she is on
// one
void settings_view_show_setup(bool offered);

#endif  // SETTINGS_VIEW_H
