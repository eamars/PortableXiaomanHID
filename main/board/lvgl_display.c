#include "lvgl_display.h"
#include "app_cfg.h"
#include "bsp.h"
#include "display_flush.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#define TAG "LVGLDisplay"

esp_lcd_panel_io_handle_t io_handle = NULL;
static esp_lcd_panel_handle_t panel_handle = NULL;
static esp_lcd_touch_handle_t touch_handle = NULL;


// ---- What each refresh costs: counted in the LVGL task, taken by any task ------------------------------------

typedef struct {
    int64_t window_start_us;
    uint32_t refreshes;
    uint64_t refresh_us_total;
    uint32_t refresh_us_max;
    uint32_t renders;
    uint64_t render_us_total;
    uint32_t render_us_max;
    uint64_t flushed_px;
    uint32_t flushed_max_px;
    uint32_t full_flushes;
} stats_acc_t;

static stats_acc_t acc;
static portMUX_TYPE acc_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t refresh_start_us, render_start_us;
static uint32_t refresh_px;


static void stats_event_cb(lv_event_t *e) {
    const int64_t now = esp_timer_get_time();
    const lv_area_t *area = lv_event_get_param(e);

    switch (lv_event_get_code(e)) {
        case LV_EVENT_REFR_START:
            refresh_start_us = now;
            refresh_px = 0;
            break;
        case LV_EVENT_RENDER_START:
            render_start_us = now;
            break;
        case LV_EVENT_RENDER_READY: {
            uint32_t us = (uint32_t) (now - render_start_us);
            portENTER_CRITICAL(&acc_lock);
            acc.renders++;
            acc.render_us_total += us;
            if (us > acc.render_us_max) acc.render_us_max = us;
            portEXIT_CRITICAL(&acc_lock);
            break;
        }
        case LV_EVENT_FLUSH_START:
            if (area != NULL) refresh_px += (uint32_t) lv_area_get_size(area);
            break;
        case LV_EVENT_REFR_READY: {
            if (refresh_px == 0) break;     // a refresh with nothing to redraw
            uint32_t us = (uint32_t) (now - refresh_start_us);
            portENTER_CRITICAL(&acc_lock);
            acc.refreshes++;
            acc.refresh_us_total += us;
            if (us > acc.refresh_us_max) acc.refresh_us_max = us;
            acc.flushed_px += refresh_px;
            if (refresh_px > acc.flushed_max_px) acc.flushed_max_px = refresh_px;
            if (refresh_px >= DISP_H_RES_PIXEL * DISP_V_RES_PIXEL) acc.full_flushes++;
            portEXIT_CRITICAL(&acc_lock);
            break;
        }
        default:
            break;
    }
}


void display_stats_take(display_stats_t *stats) {
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&acc_lock);
    stats_acc_t a = acc;
    acc = (stats_acc_t) {.window_start_us = now};
    portEXIT_CRITICAL(&acc_lock);

    *stats = (display_stats_t) {
        .window_ms = (uint32_t) ((now - a.window_start_us) / 1000),
        .refreshes = a.refreshes,
        .refresh_avg_us = a.refreshes ? (uint32_t) (a.refresh_us_total / a.refreshes) : 0,
        .refresh_max_us = a.refresh_us_max,
        .render_avg_us = a.renders ? (uint32_t) (a.render_us_total / a.renders) : 0,
        .render_max_us = a.render_us_max,
        .flushed_px = a.flushed_px,
        .flushed_max_px = a.flushed_max_px,
        .full_flushes = a.full_flushes,
    };
}


esp_err_t lvgl_display_init(i2c_master_bus_handle_t tp_i2c_handle, lv_display_t **disp) {
    ESP_RETURN_ON_ERROR(display_init(&io_handle, &panel_handle, DISPLAY_BRIGHTNESS_PCT), TAG, "panel");
    ESP_RETURN_ON_ERROR(touchscreen_init(&touch_handle, tp_i2c_handle, DISP_H_RES_PIXEL, DISP_V_RES_PIXEL, 0),
                        TAG, "touch");

    lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    lvgl_cfg.task_stack_caps = HEAPS_CAPS_ALLOC_DEFAULT_FLAGS;
    lvgl_cfg.task_stack = 16384;
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "LVGL port");

    lv_display_t *d = NULL;
    if (lvgl_port_lock(0)) {
        d = display_flush_create(io_handle, panel_handle);
        if (d != NULL) {
            acc.window_start_us = esp_timer_get_time();
            lv_display_add_event_cb(d, stats_event_cb, LV_EVENT_ALL, NULL);
        }
        lvgl_port_unlock();
    }
    ESP_RETURN_ON_FALSE(d != NULL, ESP_ERR_NO_MEM, TAG, "display buffers");

    const lvgl_port_touch_cfg_t touch_cfg = {.disp = d, .handle = touch_handle};
    lvgl_port_add_touch(&touch_cfg);

    *disp = d;
    ESP_LOGI(TAG, "Display ready");
    return ESP_OK;
}
