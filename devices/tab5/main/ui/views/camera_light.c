#include "camera_light.h"

#include "look.h"
#include "screen.h"
#include "standby.h"

// Beside the lens: right of the screen, at half its height
#define W 12                // its dark ring with it, which tells it from a bright window
#define H 72
#define RING 2
#define RIGHT 2
#define SEEN_MS 2500        // a picture takes one second: too short to notice
#define WAIT_MS 1000

static lv_obj_t *light;
static uint32_t since;
static lv_timer_t *leaving;


static void leave(lv_timer_t *t) {
    (void) t;
    lv_obj_set_hidden(light, true);
    leaving = NULL;                     // it runs once, and LVGL deletes it
}


static void show(void *arg) {
    const bool on = *(bool *) arg;
    if (light == NULL) {
        light = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(light);
        lv_obj_set_size(light, W, H);
        lv_obj_align(light, LV_ALIGN_RIGHT_MID, -RIGHT, 0);
        lv_obj_set_clickable(light, false);
        lv_obj_set_style_radius(light, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(light, C_CAMERA, 0);
        lv_obj_set_style_bg_opa(light, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(light, C_BOX, 0);
        lv_obj_set_style_border_width(light, RING, 0);
        lv_obj_set_hidden(light, true);
    }
    if (leaving) {
        lv_timer_delete(leaving);
        leaving = NULL;
    }
    if (on) {
        if (lv_obj_is_hidden(light)) {
            since = lv_tick_get();
        }
        lv_obj_set_hidden(light, false);
        return;
    }
    const uint32_t seen = lv_tick_elaps(since);
    leaving = lv_timer_create(leave, seen < SEEN_MS ? SEEN_MS - seen : 1, NULL);
    lv_timer_set_repeat_count(leaving, 1);
}


bool camera_light(bool on) {
    if (on) {
        standby_show("its camera takes a picture");     // on a dark screen nobody would see it
    }
    bool arg = on;
    return screen_run_wait(show, &arg, sizeof arg, WAIT_MS);
}


bool camera_light_over(lv_area_t *out) {
    if (light == NULL || lv_obj_is_hidden(light)) {
        return false;
    }
    lv_obj_get_coords(light, out);
    return true;
}
