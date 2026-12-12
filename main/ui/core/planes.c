#include "planes.h"

static lv_area_t covered[PLANE_COUNT];
static bool covering[PLANE_COUNT];
static bool whole[PLANE_COUNT];     // the whole screen, however it is turned
static void (*uncover_cb)(const lv_area_t *area);


static lv_area_t screen_area(void) {
    lv_display_t *d = lv_display_get_default();
    return (lv_area_t) {0, 0, lv_display_get_horizontal_resolution(d) - 1, lv_display_get_vertical_resolution(d) - 1};
}


void planes_cover(plane_t plane, const lv_area_t *opaque) {
    if (plane >= PLANE_COUNT) {
        return;
    }
    const bool was = covering[plane];
    const lv_area_t before = whole[plane] ? screen_area() : covered[plane];   // the screen as it is turned now
    whole[plane] = false;
    covering[plane] = opaque != NULL && opaque->x2 >= opaque->x1 && opaque->y2 >= opaque->y1;
    if (covering[plane]) {
        covered[plane] = *opaque;
    }
    // What it no longer covers: all it covered before, if it does not hold it still (a plane's areas are rectangles
    // that rarely move; what overlaps is only composed again)
    if (was && uncover_cb != NULL &&
        !(covering[plane] && covered[plane].x1 <= before.x1 && covered[plane].y1 <= before.y1 &&
          covered[plane].x2 >= before.x2 && covered[plane].y2 >= before.y2)) {
        uncover_cb(&before);
    }
}


void planes_cover_screen(plane_t plane, bool covers) {
    const lv_area_t all = screen_area();
    planes_cover(plane, covers ? &all : NULL);
    whole[plane] = covers;
}


int planes_covered(lv_area_t *out) {
    int n = 0;
    for (int i = 0; i < PLANE_COUNT; i++) {
        if (covering[i]) {
            out[n++] = whole[i] ? screen_area() : covered[i];
        }
    }
    return n;
}


bool planes_cover_all(void) {
    const lv_area_t all = screen_area();
    for (int i = 0; i < PLANE_COUNT; i++) {
        if (covering[i] && whole[i]) {
            return true;
        }
        if (covering[i] && covered[i].x1 <= all.x1 && covered[i].y1 <= all.y1 && covered[i].x2 >= all.x2 &&
            covered[i].y2 >= all.y2) {
            return true;
        }
    }
    return false;
}


void planes_on_uncover(void (*cb)(const lv_area_t *area)) {
    uncover_cb = cb;
}
