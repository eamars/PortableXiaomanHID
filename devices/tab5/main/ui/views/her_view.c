#include "her_view.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "face_layers.h"
#include "girl.h"
#include "her_face.h"
#include "loader.h"
#include "lvgl.h"

#define TAG "HerView"

// Her part of the screen, its left side: the same numbers as tools/face_bake/bake_board.py (TAB5)
#define LAYOUT "tab5"
#define HER_W 620
#define HER_H 720
#define TICK_MS 10

static lv_image_dsc_t frame;


static void tick(lv_timer_t *t) {
    (void) t;
    her_face_tick(lv_tick_get(), false);
}


static void open_applications(lv_event_t *e) {
    (void) e;
    loader_ask();
    esp_restart();
}


static lv_obj_t *image(lv_obj_t *screen, const lv_image_dsc_t *src) {
    lv_obj_t *img = lv_image_create(screen);
    lv_obj_set_clickable(img, false);
    lv_image_set_src(img, src);
    return img;
}


bool her_view_create(void) {
    lv_obj_t *screen = lv_screen_active();
    const lv_image_dsc_t *scene = girl_scene();
    uint16_t *px = heap_caps_aligned_alloc(128, HER_W * HER_H * 2, MALLOC_CAP_SPIRAM);
    if (px == NULL) {
        return false;
    }
    if (scene != NULL && scene->header.w >= HER_W && scene->header.h >= HER_H) {
        face_layers_behind((const uint16_t *) scene->data, scene->header.w);
    }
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
    lv_obj_t *her = image(screen, &frame);
    if (!her_face_begin(her)) {
        ESP_LOGE(TAG, "%s's face has no expressions", girl_name());
        lv_obj_clean(screen);
        return false;
    }
    lv_obj_update_layout(her);
    her_face_show(true);
    lv_timer_create(tick, TICK_MS, NULL);

    lv_obj_t *button = lv_button_create(screen);
    lv_obj_align(button, LV_ALIGN_TOP_RIGHT, -20, 16);
    lv_obj_set_style_bg_opa(button, LV_OPA_50, 0);
    lv_obj_add_event_cb(button, open_applications, LV_EVENT_CLICKED, NULL);
    lv_obj_t *label = lv_label_create(button);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_28, 0);
    lv_label_set_text(label, "Applications");
    ESP_LOGI(TAG, "%s is on the screen", girl_name());
    return true;
}
