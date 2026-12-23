#pragma once

// From here the touch controller is read at each of its reports by a task of its own, and each press, move and release
// is queued for LVGL in order: a tap that begins and ends while LVGL draws is still a tap. Called with the display up
// and LVGL locked; the port's own reading stays if the touch cannot be had
void touch_start(void);
