#ifndef LVGL_DISPLAY_H_
#define LVGL_DISPLAY_H_

#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"
#include "esp_lcd_types.h"
#include "lvgl.h"

// Bring up the panel, the touch screen, the LVGL port and the display (two full-frame buffers, partial redraws,
// the flush of display_flush.c), and start counting what each refresh costs
esp_err_t lvgl_display_init(i2c_master_bus_handle_t tp_i2c_handle, lv_display_t **disp);

// What the display did since the previous call: refreshes (a refresh redraws every area changed since the one before),
// how long they took from start to their last pixel sent, and how much of the screen they sent
typedef struct {
    uint32_t window_ms;
    uint32_t refreshes;
    uint32_t refresh_avg_us;    // start of the refresh to the end of its last flush call
    uint32_t refresh_max_us;
    uint32_t render_avg_us;     // LVGL drawing, per area drawn
    uint32_t render_max_us;
    uint64_t flushed_px;        // pixels sent to the panel
    uint32_t flushed_max_px;    // the most pixels one refresh sent
    uint32_t full_flushes;      // refreshes that sent the whole screen
} display_stats_t;

void display_stats_take(display_stats_t *stats);

extern esp_lcd_panel_io_handle_t io_handle;

#endif  // LVGL_DISPLAY_H_
