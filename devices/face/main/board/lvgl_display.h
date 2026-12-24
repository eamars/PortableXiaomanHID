#ifndef LVGL_DISPLAY_H_
#define LVGL_DISPLAY_H_

#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "esp_lcd_types.h"
#include "display_stats.h"
#include "lvgl.h"

// Bring up the panel, the touch screen, the LVGL port and the display (two full-frame buffers, partial redraws,
// the flush of display_flush.c), and start counting what each refresh costs
esp_err_t lvgl_display_init(i2c_master_bus_handle_t tp_i2c_handle, lv_display_t **disp);

extern esp_lcd_panel_io_handle_t io_handle;

// The screen's brightness, in percent (30 to 100), kept in NVS (ADR-011); storing it does not light the panel
uint8_t display_brightness(void);
bool display_brightness_keep(uint8_t pct);

// The panel asleep and nothing drawn (true), or lit and drawn again: on the screen's task (standby.c, ADR-012)
void display_dark(bool dark);

#endif  // LVGL_DISPLAY_H_
