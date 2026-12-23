#include "lvgl_display.h"
#include "rtt.h"
#include "standby.h"
#include "app_cfg.h"
#include "bsp.h"
#include "display_flush.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"

#define TAG "LVGLDisplay"

esp_lcd_panel_io_handle_t io_handle = NULL;

#define BRIGHT_NVS "screen"
#define BRIGHT_KEY "bright"
static uint8_t bright;   // 0 until read

uint8_t display_brightness(void) {
    if (bright == 0) {
        uint8_t v = DISPLAY_BRIGHTNESS_PCT;
        nvs_handle_t h;
        if (nvs_open(BRIGHT_NVS, NVS_READONLY, &h) == ESP_OK) {
            nvs_get_u8(h, BRIGHT_KEY, &v);
            nvs_close(h);
        }
        bright = v >= 30 && v <= 100 ? v : DISPLAY_BRIGHTNESS_PCT;
    }
    return bright;
}

bool display_brightness_keep(uint8_t pct) {
    nvs_handle_t h;
    esp_err_t e = nvs_open(BRIGHT_NVS, NVS_READWRITE, &h);
    if (e == ESP_OK) {
        e = nvs_set_u8(h, BRIGHT_KEY, pct);
        if (e == ESP_OK) {
            e = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (e == ESP_OK) {
        bright = pct;
    }
    return e == ESP_OK;
}
static esp_lcd_panel_handle_t panel_handle = NULL;
static esp_lcd_touch_handle_t touch_handle = NULL;


static bool lit;                                // the panel lit after the start (ADR-014)

// A refresh that drew something, started at start_us
static void frame_drawn(int64_t start_us) {
    if (!lit) {                     // her first frame: the panel, on since its start at 0, fades in onto it
        lit = true;
        set_display_brightness(&io_handle, display_brightness());
    }
    rtt_frame(start_us);
    standby_frame(start_us);
}


static lv_indev_t *touch_indev;

// The touch chip's interrupt, as esp_lvgl_port's own (it wakes the screen's task to read it), timed
static void IRAM_ATTR touch_interrupt(esp_lcd_touch_handle_t tp) {
    (void) tp;
    display_probe_touched(touch_indev);
    lvgl_port_task_wake(LVGL_PORT_EVENT_TOUCH, touch_indev);
}


esp_err_t lvgl_display_init(i2c_master_bus_handle_t tp_i2c_handle, lv_display_t **disp) {
    ESP_RETURN_ON_ERROR(display_init(&io_handle, &panel_handle), TAG, "panel");
    ESP_RETURN_ON_ERROR(touchscreen_init(&touch_handle, tp_i2c_handle, DISP_H_RES_PIXEL, DISP_V_RES_PIXEL, 0),
                        TAG, "touch");

    lvgl_port_cfg_t lvgl_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    lvgl_cfg.task_stack_caps = HEAPS_CAPS_ALLOC_DEFAULT_FLAGS;
    lvgl_cfg.task_stack = 16384;
    lvgl_cfg.task_priority = PRIO_SCREEN;
    lvgl_cfg.task_affinity = CORE_SCREEN;
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "LVGL port");

    lv_display_t *d = NULL;
    if (lvgl_port_lock(0)) {
        d = display_flush_create(io_handle, panel_handle);
        if (d != NULL) {
            display_stats_start(d, frame_drawn);
        }
        lvgl_port_unlock();
    }
    ESP_RETURN_ON_FALSE(d != NULL, ESP_ERR_NO_MEM, TAG, "display buffers");

    const lvgl_port_touch_cfg_t touch_cfg = {.disp = d, .handle = touch_handle};
    touch_indev = lvgl_port_add_touch(&touch_cfg);
    if (touch_indev != NULL && lvgl_port_lock(0)) {
        display_probe_indev(touch_indev);
        esp_lcd_touch_register_interrupt_callback(touch_handle, touch_interrupt);
        lvgl_port_unlock();
    }

    *disp = d;
    ESP_LOGI(TAG, "Display ready");
    return ESP_OK;
}


// The panel dark (after its fade to brightness 0, standby.c): nothing marked to be drawn, so LVGL draws nothing, then display off and the panel's own sleep (no light, no
// heat; its refresh pulses stop, which the flush takes as a gap). Lit: sleep-out (the panel needs 60 ms, set_display_
// sleep waits them), display on at her brightness, the whole screen drawn again. On the screen's task (ADR-012)
void display_dark(bool dark) {
    lv_display_t *d = lv_display_get_default();
    if (dark) {
        // Nothing marks the screen to be drawn while dark (a change would resume LVGL's refresh by itself)
        lv_display_enable_invalidation(d, false);
        set_display_on(panel_handle, false);   // after every strip of the last frame has left the bus
        set_display_sleep(io_handle, true);
    } else {
        set_display_sleep(io_handle, false);
        set_display_brightness(&io_handle, 0);
        set_display_on(panel_handle, true);
        set_display_brightness(&io_handle, display_brightness());   // fades in while the screen is drawn (ADR-014)
        lv_display_enable_invalidation(d, true);
        lv_obj_invalidate(lv_screen_active());
    }
}
