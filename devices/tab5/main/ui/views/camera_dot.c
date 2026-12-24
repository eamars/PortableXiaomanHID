#include "camera_dot.h"

#include "look.h"
#include "screen.h"
#include "standby.h"

#define SIZE 20             // its dark ring with it, which tells it from a bright window
#define RING 2
#define RIGHT 2
#define TOP 2
#define SEEN_MS 2500        // a picture takes one second: too short to notice
#define WAIT_MS 1000

static lv_obj_t *dot;
static uint32_t since;
static lv_timer_t *leaving;


static void leave(lv_timer_t *t) {
    (void) t;
    lv_obj_set_hidden(dot, true);
    leaving = NULL;                     // it runs once, and LVGL deletes it
}


static void show(void *arg) {
    const bool on = *(bool *) arg;
    if (dot == NULL) {
        dot = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, SIZE, SIZE);
        lv_obj_align(dot, LV_ALIGN_TOP_RIGHT, -RIGHT, TOP);
        lv_obj_set_clickable(dot, false);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, C_CAMERA, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(dot, C_BOX, 0);
        lv_obj_set_style_border_width(dot, RING, 0);
        lv_obj_set_hidden(dot, true);
    }
    if (leaving) {
        lv_timer_delete(leaving);
        leaving = NULL;
    }
    if (on) {
        if (lv_obj_is_hidden(dot)) {
            since = lv_tick_get();
        }
        lv_obj_set_hidden(dot, false);
        return;
    }
    const uint32_t seen = lv_tick_elaps(since);
    leaving = lv_timer_create(leave, seen < SEEN_MS ? SEEN_MS - seen : 1, NULL);
    lv_timer_set_repeat_count(leaving, 1);
}


bool camera_dot(bool on) {
    if (on) {
        standby_show("its camera takes a picture");     // on a dark screen nobody would see it
    }
    bool arg = on;
    return screen_run_wait(show, &arg, sizeof arg, WAIT_MS);
}


bool camera_dot_over(lv_area_t *out) {
    if (dot == NULL || lv_obj_is_hidden(dot)) {
        return false;
    }
    lv_obj_get_coords(dot, out);
    return true;
}
