#include "her_view.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "face_layers.h"
#include "girl.h"
#include "her_face.h"
#include "her_touch.h"
#include "location.h"
#include "look.h"
#include "lvgl.h"
#include "panel.h"
#include "planes.h"
#include "rtt.h"
#include "standby.h"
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
#define FADE_PIECES_MAX 32
#define OTHER_CORE 1
#define COMPOSE_PRIORITY 4      // as LVGL's own task, which waits for it

// She goes to another place as in a galgame: she and the place fade to black, and the new one comes up; what is said and typed
// stays lit. The clock's light changes the same way, slowly
#define FADE_MS 350
#define FADE_SLOW_MS 1200
#define FADE_STEP_MS 15
#define STRIP_ALIGN 128
#define LIT 32                  // of the picture's light, all of it

static lv_image_dsc_t frame;
static lv_obj_t *her, *behind;
static const lv_image_dsc_t *place;     // where she is; NULL: black behind her
static struct {
    lv_timer_t *timer;                  // NULL: none under way
    const lv_image_dsc_t *next;         // the place to come up once it is black; NULL: it is there
    int light, from;                    // the light now, and where this half began
    uint32_t begun, ms;                 // of this half
    uint32_t steps, busy_us, longest_us;
    bool quiet;                         // she is composed, not shown
    uint16_t *strips[2];                // in the fast memory
    int32_t strip_px;
    int strip;
} fade;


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
    if (fade.quiet) {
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


static void fade_end(void);

const lv_image_dsc_t *her_view_dimmed(void) {
    static lv_image_dsc_t whole;
    static uint16_t *px;
    fade_end();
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
        const uint16_t *hers = (const uint16_t *) frame.data + y * HER_W;
        const uint16_t *there = place != NULL ? (const uint16_t *) place->data + y * SCREEN_W : NULL;
        for (int x = 0; x < SCREEN_W; x++) {
            px[y * SCREEN_W + x] = dimmed(x < HER_W ? hers[x] : there != NULL ? there[x] : 0);
        }
    }
    return &whole;
}


static lv_obj_t *image(lv_obj_t *screen, const lv_image_dsc_t *src) {
    lv_obj_t *img = lv_image_create(screen);
    lv_obj_set_clickable(img, false);
    if (src != NULL) {
        lv_image_set_src(img, src);
    }
    return img;
}


static const char *layout_now(int *w, int *h) {
    *w = HER_W;
    *h = HER_H;
    return LAYOUT;
}


static void put_behind(const lv_image_dsc_t *to) {
    place = to != NULL && to->header.w == SCREEN_W && to->header.h == SCREEN_H ? to : NULL;
    face_layers_behind(place != NULL ? (const uint16_t *) place->data : NULL, SCREEN_W);
}


// ---- From one place to the next ----

static inline uint32_t darker(uint32_t two, uint32_t light) {
    return ((two & 0x07E0F81F) * light >> 5 & 0x07E0F81F) | ((two >> 5 & 0x07C0F83F) * light & 0xF81F07E0);
}

// n pixels in `light` of their own, two at a time where both lie so
static void darken(uint16_t *to, const uint16_t *from, int32_t n, uint32_t light) {
    if ((((uintptr_t) to | (uintptr_t) from) & 3) == 0) {
        for (; n >= 2; n -= 2, to += 2, from += 2) {
            *(uint32_t *) to = darker(*(const uint32_t *) from, light);
        }
    }
    for (; n > 0; n--) {
        *to++ = (uint16_t) darker(*from++, light);
    }
}


// Part of the screen's picture, her and the place, in the light it has now, straight to the panel: a strip is made in the fast
// memory while the one before is copied
static void show_part(const lv_area_t *part) {
    const int32_t w = lv_area_get_width(part), hers = LV_CLAMP(0, HER_W - part->x1, w), rows = LV_MAX(fade.strip_px / w, 1);
    for (int32_t y = part->y1; y <= part->y2; y += rows) {
        const lv_area_t a = {0, 0, w - 1, LV_MIN(rows, part->y2 - y + 1) - 1};
        uint16_t *strip = fade.strips[fade.strip], *to = strip;
        fade.strip = !fade.strip;
        for (int32_t r = 0; r <= a.y2; r++, to += w) {
            darken(to, (const uint16_t *) frame.data + (y + r) * HER_W + part->x1, hers, (uint32_t) fade.light);
            if (place != NULL) {
                darken(to + hers, (const uint16_t *) place->data + (y + r) * SCREEN_W + part->x1 + hers, w - hers, (uint32_t) fade.light);
            } else {
                memset(to + hers, 0, (size_t) (w - hers) * 2);
            }
        }
        panel_show_wait();
        if (!panel_show(strip, w, a.y2 + 1, &a, part->x1, y)) {
            lv_obj_invalidate_area(behind, part);
        }
    }
}


// LVGL draws her and the place in that light too, where it draws them
static void tint(void) {
    lv_display_t *disp = lv_obj_get_display(her);
    const lv_opa_t dark = (lv_opa_t) (255 - fade.light * 255 / LIT);
    lv_display_enable_invalidation(disp, false);
    lv_obj_set_style_image_recolor_opa(her, dark, 0);
    lv_obj_set_style_image_recolor_opa(behind, dark, 0);
    lv_display_enable_invalidation(disp, true);
}


// All of the screen's picture but where something lies over it. Of that, LVGL draws what is not solid: corners, the time
static void fade_show(void) {
    const lv_area_t all = {0, 0, SCREEN_W - 1, SCREEN_H - 1};
    lv_area_t over[TALK_OVER_MAX], solid[PLANES_MAX], pieces[FADE_PIECES_MAX];
    const int over_n = talk_view_over(over), solid_n = planes_covered(solid);
    int n = planes_less(&all, over, over_n, pieces, FADE_PIECES_MAX);
    // The strips are LVGL's own, which it draws in: free between two drawings, once what it drew has gone to the panel
    const lv_draw_buf_t *lvgl = lv_display_get_buf_active(lv_obj_get_display(her));
    fade.strip_px = (int32_t) (lvgl->data_size / 2 / STRIP_ALIGN * STRIP_ALIGN / 2);
    fade.strips[0] = (uint16_t *) lvgl->data;
    fade.strips[1] = fade.strips[0] + fade.strip_px;
    panel_show_wait();
    tint();
    if (n < 0) {
        lv_obj_invalidate(lv_obj_get_parent(her));
    }
    for (int i = 0; i < n; i++) {
        show_part(&pieces[i]);
    }
    panel_show_wait();
    for (int i = 0; i < over_n; i++) {
        n = planes_less(&over[i], solid, solid_n, pieces, FADE_PIECES_MAX);
        for (int k = 0; k < n; k++) {
            lv_obj_invalidate_area(behind, &pieces[k]);
        }
        if (n < 0) {
            lv_obj_invalidate_area(behind, &over[i]);
        }
    }
}


static void arrive(void) {
    lv_display_t *disp = lv_obj_get_display(her);
    put_behind(fade.next);
    lv_display_enable_invalidation(disp, false);        // what shows of it is drawn as the light comes back
    lv_image_set_src(behind, place);
    lv_display_enable_invalidation(disp, true);
    fade.next = NULL;
    her_face_hold(false);
    fade.quiet = true;
    her_face_show(true);
    fade.quiet = false;
    her_face_hold(fade.timer != NULL);
    location_shown();
}


static void fade_stop(void) {
    ESP_LOGI(TAG, "faded in %lu steps, %lu us each, %lu at most", (unsigned long) fade.steps,
             (unsigned long) (fade.busy_us / LV_MAX(fade.steps, 1)), (unsigned long) fade.longest_us);
    lv_timer_delete(fade.timer);
    fade.timer = NULL;
    fade.light = LIT;
    tint();
    her_face_hold(false);
    her_face_show(false);               // what changed of her meanwhile
}

// At once in the new place, all lit
static void fade_end(void) {
    if (fade.timer == NULL) {
        return;
    }
    if (fade.next != NULL) {
        arrive();
    }
    fade_stop();
    lv_obj_invalidate(lv_obj_get_parent(her));
}


static void fade_step(lv_timer_t *t) {
    (void) t;
    if (standby_state() == STANDBY_DARK || planes_cover_all()) {
        fade_end();
        return;
    }
    const int64_t t0 = esp_timer_get_time();
    const bool out = fade.next != NULL;
    const uint32_t ms = LV_MIN(lv_tick_elaps(fade.begun), fade.ms);
    fade.light = fade.from + ((out ? 0 : LIT) - fade.from) * (int) ms / (int) fade.ms;
    fade_show();
    const uint32_t us = (uint32_t) (esp_timer_get_time() - t0);
    fade.steps++;
    fade.busy_us += us;
    fade.longest_us = LV_MAX(fade.longest_us, us);
    if (ms < fade.ms) {
        return;
    }
    if (out) {
        arrive();
        fade.from = 0;
        fade.begun = lv_tick_get();
    } else {
        fade_stop();
    }
}


static void went(const lv_image_dsc_t *to, bool slowly) {
    if (standby_state() == STANDBY_DARK || planes_cover_all()) {
        fade_end();
        fade.next = to;
        arrive();
        lv_obj_invalidate(lv_obj_get_parent(her));
        return;
    }
    fade.next = to;                     // while the last one still comes up: down again from where it is
    fade.from = fade.timer != NULL ? fade.light : LIT;
    fade.begun = lv_tick_get();
    fade.ms = slowly ? FADE_SLOW_MS : FADE_MS;
    if (fade.timer == NULL) {
        fade.steps = fade.busy_us = fade.longest_us = 0;
        her_face_hold(true);
        fade.timer = lv_timer_create(fade_step, FADE_STEP_MS, NULL);
    }
}


bool her_view_create(void) {
    lv_obj_t *screen = lv_screen_active();
    uint16_t *px = heap_caps_aligned_alloc(128, HER_W * HER_H * 2, MALLOC_CAP_SPIRAM);
    if (px == NULL) {
        return false;
    }
    put_behind(location_picture());
    behind = image(screen, place);
    face_layers_two_cores(OTHER_CORE, COMPOSE_PRIORITY);
    if (!face_layers_open(LAYOUT, px, HER_W, HER_H)) {
        ESP_LOGE(TAG, "%s's face is not one for the Tab5 (bake_board.py --tab5)", girl_name());
        lv_obj_clean(screen);
        heap_caps_free(px);
        return false;
    }
    frame = (lv_image_dsc_t) {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = HER_W, .h = HER_H, .stride = HER_W * 2},
        .data_size = HER_W * HER_H * 2,
        .data = (const uint8_t *) px,
    };
    lv_obj_set_scrollable(screen, false);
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
    location_on_change(went);
    ESP_LOGI(TAG, "%s is on the screen", girl_name());
    return true;
}
