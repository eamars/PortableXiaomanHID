#include "her_view.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "face_layers.h"
#include "girl.h"
#include "her_face.h"
#include "her_touch.h"
#include "look.h"
#include "lvgl.h"
#include "panel.h"
#include "planes.h"
#include "rtt.h"
#include "talk_view.h"

#define TAG "HerView"

// Her part of the screen, its left side: the same numbers as tools/face_bake/bake_board.py (TAB5)
#define LAYOUT "tab5"
#define HER_W 620
#define HER_H 720
#define SCREEN_W 1280
#define SCREEN_H 720
#define TICK_MS 10
#define PIECES_MAX 16
#define OTHER_CORE 1
#define COMPOSE_PRIORITY 4      // as LVGL's own task, which waits for it

static lv_image_dsc_t frame;
static lv_obj_t *her;


static void tick(lv_timer_t *t) {
    (void) t;
    const uint32_t now = lv_tick_get();
    her_touch_tick(now);
    her_face_tick(now, talk_view_tick(now));
}


// A band of her just composed goes straight to the panel but where something lies over her: her box's corners, its tag,
// the line. There LVGL draws
static void show_composed(const lv_area_t *area) {
    if (area == NULL) {
        panel_show_wait();
        return;
    }
    lv_area_t over[TALK_OVER_MAX], pieces[PIECES_MAX];
    const int over_n = talk_view_over(over), n = planes_less(area, over, over_n, pieces, PIECES_MAX);
    if (n < 0) {
        lv_obj_invalidate_area(her, area);
        return;
    }
    for (int i = 0; i < n; i++) {
        if (!panel_show((const uint16_t *) frame.data, HER_W, HER_H, &pieces[i], pieces[i].x1, pieces[i].y1)) {
            lv_obj_invalidate_area(her, &pieces[i]);
        }
    }
    for (int i = 0; i < over_n; i++) {
        lv_area_t c;
        if (planes_overlap(&c, area, &over[i])) {
            lv_obj_invalidate_area(her, &c);
        }
    }
}


static void on_shown(const char *name) {
    rtt_applied(strcmp(name, "thinking") == 0 ? RTT_THINK : RTT_FACE);
}


static uint16_t dimmed(uint16_t c) {
    enum { R = C_DIM >> 16, G = C_DIM >> 8 & 0xFF, B = C_DIM & 0xFF, S = DIM_SHARE };
    const uint32_t r = ((c >> 11) * 255 / 31 * (255 - S) + R * S) / 255, g = ((c >> 5 & 63) * 255 / 63 * (255 - S) + G * S) / 255,
                   b = ((c & 31) * 255 / 31 * (255 - S) + B * S) / 255;
    return (uint16_t) (r >> 3 << 11 | g >> 2 << 5 | b >> 3);
}


const lv_image_dsc_t *her_view_dimmed(void) {
    static lv_image_dsc_t whole;
    static uint16_t *px;
    const lv_image_dsc_t *scene = girl_scene();
    if (px == NULL) {
        px = heap_caps_aligned_alloc(128, SCREEN_W * SCREEN_H * 2, MALLOC_CAP_SPIRAM);
        if (px == NULL) {
            return NULL;
        }
        whole = (lv_image_dsc_t) {
            .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = SCREEN_W, .h = SCREEN_H, .stride = SCREEN_W * 2},
            .data_size = SCREEN_W * SCREEN_H * 2, .data = (const uint8_t *) px,
        };
    }
    for (int y = 0; y < SCREEN_H; y++) {
        const uint16_t *her = (const uint16_t *) frame.data + y * HER_W;
        const uint16_t *behind = scene != NULL ? (const uint16_t *) scene->data + y * SCREEN_W : NULL;
        for (int x = 0; x < SCREEN_W; x++) {
            px[y * SCREEN_W + x] = dimmed(x < HER_W ? her[x] : behind != NULL ? behind[x] : 0);
        }
    }
    return &whole;
}


static lv_obj_t *image(lv_obj_t *screen, const lv_image_dsc_t *src) {
    lv_obj_t *img = lv_image_create(screen);
    lv_obj_set_clickable(img, false);
    lv_image_set_src(img, src);
    return img;
}


static const char *layout_now(int *w, int *h) {
    *w = HER_W;
    *h = HER_H;
    return LAYOUT;
}


bool her_view_create(void) {
    lv_obj_t *screen = lv_screen_active();
    const lv_image_dsc_t *scene = girl_scene();
    uint16_t *px = heap_caps_aligned_alloc(128, HER_W * HER_H * 2, MALLOC_CAP_SPIRAM);
    if (px == NULL) {
        return false;
    }
    if (scene != NULL && scene->header.w == SCREEN_W && scene->header.h == SCREEN_H) {
        face_layers_behind((const uint16_t *) scene->data, scene->header.w);
    }
    face_layers_two_cores(OTHER_CORE, COMPOSE_PRIORITY);
    if (!face_layers_open(LAYOUT, px, HER_W, HER_H)) {
        ESP_LOGE(TAG, "%s's face is not one for the Tab5 (bake_board.py --tab5)", girl_name());
        heap_caps_free(px);
        return false;
    }
    frame = (lv_image_dsc_t) {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = HER_W, .h = HER_H, .stride = HER_W * 2},
        .data_size = HER_W * HER_H * 2,
        .data = (const uint8_t *) px,
    };
    lv_obj_set_scrollable(screen, false);
    if (scene != NULL) {
        image(screen, scene);
    }
    her = image(screen, &frame);
    if (!her_face_begin(her)) {
        ESP_LOGE(TAG, "%s's face has no expressions", girl_name());
        lv_obj_clean(screen);
        return false;
    }
    lv_obj_set_clickable(her, true);
    her_touch_watch(her, layout_now);
    lv_obj_update_layout(her);
    her_face_show(true);
    her_face_on_shown(on_shown);
    talk_view_create(screen);
    face_layers_show_with(show_composed);
    lv_timer_create(tick, TICK_MS, NULL);
    ESP_LOGI(TAG, "%s is on the screen", girl_name());
    return true;
}
