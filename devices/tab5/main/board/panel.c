// From the Open Weapon Mount Computer's planning station, on the same Tab5 (its devices/station/main/board/st_display_esp.c)

#include "panel.h"

#include "bsp/esp-bsp.h"
#include "driver/ppa.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"

static const char *TAG = "panel";

static ppa_client_handle_t s_srm;
static void *s_fb;
static int s_panel_w, s_panel_h;

/* The start of esp_lvgl_port's own record of a display (2.9.3, its esp_lvgl_port_disp.c), which holds the panel the
 * BSP made and keeps to itself. Its disp_drv is checked against the display before the panel is used: a port whose
 * record differs leaves the port's own flush in place. */
typedef struct {
    int disp_type;
    esp_lcd_panel_io_handle_t io_handle;
    esp_lcd_panel_handle_t panel_handle;
    esp_lcd_panel_handle_t control_handle;
    lvgl_port_rotation_cfg_t rotation;
    lv_color_t *draw_buffs[3];
    uint8_t *oled_buffer;
    lv_display_t *disp_drv;
} port_display_t;

static bool turned(ppa_client_handle_t client, ppa_event_data_t *event, void *disp) {
    (void)client;
    (void)event;
    lv_display_flush_ready(disp);
    return false;
}

/* LVGL draws landscape, the panel scans out portrait: the PPA turns each part drawn straight into the
 * panel's frame buffer, and LVGL draws the next part into its other buffer meanwhile */
static void flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px) {
    uint32_t w = (uint32_t)lv_area_get_width(area), h = (uint32_t)lv_area_get_height(area);
    ppa_srm_oper_config_t op = {
        .in = {.buffer = px, .pic_w = w, .pic_h = h, .block_w = w, .block_h = h, .srm_cm = PPA_SRM_COLOR_MODE_RGB565},
        .out = {.buffer = s_fb,
                .buffer_size = (uint32_t)(s_panel_w * s_panel_h * 2),
                .pic_w = (uint32_t)s_panel_w,
                .pic_h = (uint32_t)s_panel_h,
                .block_offset_x = (uint32_t)area->y1,
                .block_offset_y = (uint32_t)(s_panel_h - area->x2 - 1),
                .srm_cm = PPA_SRM_COLOR_MODE_RGB565},
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_90,
        .scale_x = 1.0f,
        .scale_y = 1.0f,
        .mode = PPA_TRANS_MODE_NON_BLOCKING,
        .user_data = disp,
    };
    if (ppa_do_scale_rotate_mirror(s_srm, &op) != ESP_OK) {
        lv_display_flush_ready(disp);
    }
}

static void flush_start(lv_display_t *disp, int panel_w, int panel_h) {
    const port_display_t *port = lv_display_get_driver_data(disp);
    if (!port || port->disp_drv != disp || !port->panel_handle) {
        ESP_LOGW(TAG, "the port's record is not as expected: its own flush kept");
        return;
    }
    void *fb = NULL;
    ppa_client_config_t client = {.oper_type = PPA_OPERATION_SRM, .max_pending_trans_num = 2};
    ppa_event_callbacks_t cbs = {.on_trans_done = turned};
    if (esp_lcd_dpi_panel_get_frame_buffer(port->panel_handle, 1, &fb) != ESP_OK ||
        ppa_register_client(&client, &s_srm) != ESP_OK || ppa_client_register_event_callbacks(s_srm, &cbs) != ESP_OK) {
        ESP_LOGW(TAG, "no frame buffer or no PPA: the port's own flush kept");
        return;
    }
    s_fb = fb;
    s_panel_w = panel_w;
    s_panel_h = panel_h;
    lv_display_set_flush_cb(disp, flush);
    ESP_LOGI(TAG, "each part drawn turned into the panel by the PPA");
}

/* LVGL's task's stack: a page is built whole in it, and the remote control's picture of the screen drawn */
#define LVGL_TASK_STACK (24 * 1024)
#define BUFFER_ROWS 100

esp_err_t panel_start(lv_display_t **disp) {
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_H_RES * BUFFER_ROWS,
        .double_buffer = true,
        .flags = {.buff_dma = false, .buff_spiram = true, .sw_rotate = true},
    };
    cfg.lvgl_port_cfg.task_stack = LVGL_TASK_STACK;
    *disp = bsp_display_start_with_config(&cfg);
    if (*disp == NULL) {
        return ESP_FAIL;
    }
    lvgl_port_lock(0);              /* LVGL's task runs already */
    bsp_display_rotate(*disp, LV_DISPLAY_ROTATION_90);
    flush_start(*disp, BSP_LCD_H_RES, BSP_LCD_V_RES);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    lvgl_port_unlock();
    return ESP_OK;
}

void panel_light(int percent) {
    bsp_display_brightness_set(percent);
}
