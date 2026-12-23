// From the Open Weapon Mount Computer's planning station, on the same Tab5 (its devices/station/main/board/st_display_esp.c)

#include "panel.h"

#include "bsp/esp-bsp.h"
#include "driver/ppa.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

static const char *TAG = "panel";

static ppa_client_handle_t s_copier;
#define JOBS_WAITING 4
static SemaphoreHandle_t s_free;     /* one for each job that may wait at once; all taken back: all done */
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

static bool copied(ppa_client_handle_t client, ppa_event_data_t *event, void *disp) {
    (void)client;
    (void)event;
    if (disp != NULL) {
        lv_display_flush_ready(disp);
    }
    BaseType_t woke = pdFALSE;
    xSemaphoreGiveFromISR(s_free, &woke);
    return woke == pdTRUE;
}

/* The screen is landscape, the panel scans out portrait: the PPA turns each part drawn straight into the panel's frame
 * buffer. LVGL draws the next part into its other buffer meanwhile */
static ppa_srm_oper_config_t turn(const void *px, uint32_t pic_w, uint32_t pic_h, const lv_area_t *part, int32_t x, int32_t y) {
    const uint32_t w = (uint32_t)lv_area_get_width(part), h = (uint32_t)lv_area_get_height(part);
    return (ppa_srm_oper_config_t) {
        .in = {.buffer = px, .pic_w = pic_w, .pic_h = pic_h, .block_w = w, .block_h = h, .block_offset_x = (uint32_t)part->x1,
               .block_offset_y = (uint32_t)part->y1, .srm_cm = PPA_SRM_COLOR_MODE_RGB565},
        .out = {.buffer = s_fb,
                .buffer_size = (uint32_t)(s_panel_w * s_panel_h * 2),
                .pic_w = (uint32_t)s_panel_w,
                .pic_h = (uint32_t)s_panel_h,
                .block_offset_x = (uint32_t)y,
                .block_offset_y = (uint32_t)(s_panel_h - (x + (int32_t)w)),
                .srm_cm = PPA_SRM_COLOR_MODE_RGB565},
        .rotation_angle = PPA_SRM_ROTATION_ANGLE_90,
        .scale_x = 1.0f,
        .scale_y = 1.0f,
    };
}

/* This chip's copier works in pieces, 16 by 64 of the screen's pixels, and now and then stops for good at a part whose last
 * piece is small: seen with 96 to 127 pixels, once in 3,000 to 26,000 parts (ADR-015). Below 96 its driver knows, and goes
 * another way about it. How much of such a part's width to copy first, so that neither that nor the rest is one */
#define PIECE_W 16
#define PIECE_H 64
#define LAST_BAD_FROM 96
#define LAST_BAD_TO 256             /* with room */

static int32_t safe_width(int32_t w, int32_t h) {
    const int32_t last_w = (w - 1) % PIECE_W + 1, last_h = (h - 1) % PIECE_H + 1, last = last_w * last_h;
    if ((w <= PIECE_W && h <= PIECE_H) || last < LAST_BAD_FROM || last >= LAST_BAD_TO) {
        return w;
    }
    return w - last_w + (LAST_BAD_FROM - 1) / last_h;
}

/* `part` of a picture to x, y on the screen. `disp`: whose flush is done with it, or NULL */
static bool copy(const void *px, int32_t pic_w, int32_t pic_h, const lv_area_t *part, int32_t x, int32_t y, lv_display_t *disp) {
    lv_area_t p = *part;
    while (p.x1 <= part->x2) {
        p.x2 = p.x1 + safe_width(part->x2 - p.x1 + 1, lv_area_get_height(part)) - 1;
        ppa_srm_oper_config_t op = turn(px, (uint32_t)pic_w, (uint32_t)pic_h, &p, x + p.x1 - part->x1, y);
        op.mode = PPA_TRANS_MODE_NON_BLOCKING;
        op.user_data = p.x2 == part->x2 ? disp : NULL;
        xSemaphoreTake(s_free, portMAX_DELAY);
        if (ppa_do_scale_rotate_mirror(s_copier, &op) != ESP_OK) {
            xSemaphoreGive(s_free);
            return false;
        }
        p.x1 = p.x2 + 1;
    }
    return true;
}

static void flush(lv_display_t *disp, const lv_area_t *area, uint8_t *px) {
    const lv_area_t part = {0, 0, lv_area_get_width(area) - 1, lv_area_get_height(area) - 1};
    if (!copy(px, part.x2 + 1, part.y2 + 1, &part, area->x1, area->y1, disp)) {
        lv_display_flush_ready(disp);
    }
}

#define NVS_SPACE "screen"
#define NVS_BRIGHTNESS "brightness"

static int s_brightness;        // 0: not read yet

static panel_shown_t s_shown;

panel_shown_t panel_shown_take(void) {
    const panel_shown_t s = s_shown;
    s_shown = (panel_shown_t) {0};
    return s;
}

bool panel_show(const uint16_t *picture, int32_t pic_w, int32_t pic_h, const lv_area_t *part, int32_t x, int32_t y) {
    if (s_copier == NULL || !copy(picture, pic_w, pic_h, part, x, y, NULL)) {
        return false;
    }
    s_shown.calls++;
    s_shown.px += lv_area_get_size(part);
    return true;
}

void panel_show_wait(void) {
    const int64_t t0 = esp_timer_get_time();
    for (int i = 0; s_copier != NULL && i < JOBS_WAITING; i++) {
        xSemaphoreTake(s_free, portMAX_DELAY);
    }
    for (int i = 0; s_copier != NULL && i < JOBS_WAITING; i++) {
        xSemaphoreGive(s_free);
    }
    s_shown.us += (uint32_t)(esp_timer_get_time() - t0);
}

static void flush_start(lv_display_t *disp, int panel_w, int panel_h) {
    const port_display_t *port = lv_display_get_driver_data(disp);
    if (!port || port->disp_drv != disp || !port->panel_handle) {
        ESP_LOGW(TAG, "the port's record is not as expected: its own flush kept");
        return;
    }
    void *fb = NULL;
    ppa_client_handle_t copier = NULL;
    const ppa_client_config_t client = {.oper_type = PPA_OPERATION_SRM, .max_pending_trans_num = JOBS_WAITING};
    const ppa_event_callbacks_t cbs = {.on_trans_done = copied};
    s_free = xSemaphoreCreateCounting(JOBS_WAITING, JOBS_WAITING);
    if (s_free == NULL || esp_lcd_dpi_panel_get_frame_buffer(port->panel_handle, 1, &fb) != ESP_OK ||
        ppa_register_client(&client, &copier) != ESP_OK || ppa_client_register_event_callbacks(copier, &cbs) != ESP_OK) {
        ESP_LOGW(TAG, "no frame buffer or no PPA: the port's own flush kept");
        return;
    }
    s_fb = fb;
    s_panel_w = panel_w;
    s_panel_h = panel_h;
    s_copier = copier;
    lv_display_set_flush_cb(disp, flush);
    ESP_LOGI(TAG, "each part drawn turned into the panel by the PPA");
}

/* LVGL's task's stack: a page is built whole in it, and the remote control's picture of the screen drawn */
#define LVGL_TASK_STACK (24 * 1024)
/* Small enough for the fast memory: the history scrolls at 22 frames a second there, 13 in the PSRAM */
#define BUFFER_ROWS 32

esp_err_t panel_start(lv_display_t **disp) {
    bsp_display_cfg_t cfg = {
        .lvgl_port_cfg = ESP_LVGL_PORT_INIT_CONFIG(),
        .buffer_size = BSP_LCD_H_RES * BUFFER_ROWS,
        .double_buffer = true,
        .flags = {.buff_dma = true, .buff_spiram = false, .sw_rotate = true},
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


int panel_brightness(void) {
    if (s_brightness == 0) {
        nvs_handle_t h;
        uint8_t kept = PANEL_BRIGHTNESS;
        if (nvs_open(NVS_SPACE, NVS_READONLY, &h) == ESP_OK) {
            nvs_get_u8(h, NVS_BRIGHTNESS, &kept);
            nvs_close(h);
        }
        s_brightness = kept;
    }
    return s_brightness;
}


bool panel_set_brightness(int percent) {
    nvs_handle_t h;
    s_brightness = percent;
    panel_light(percent);
    if (nvs_open(NVS_SPACE, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    const bool kept = nvs_set_u8(h, NVS_BRIGHTNESS, (uint8_t) percent) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return kept;
}
