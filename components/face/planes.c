#include "planes.h"

#include <string.h>

static lv_area_t covered[PLANES_MAX];
static bool covering[PLANES_MAX];
static bool whole[PLANES_MAX];     // the whole screen, however it is turned
static void (*uncover_cb)(const lv_area_t *area);


static lv_area_t screen_area(void) {
    lv_display_t *d = lv_display_get_default();
    return (lv_area_t) {0, 0, lv_display_get_horizontal_resolution(d) - 1, lv_display_get_vertical_resolution(d) - 1};
}


void planes_cover(plane_t plane, const lv_area_t *opaque) {
    if (plane >= PLANES_MAX) {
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
    for (int i = 0; i < PLANES_MAX; i++) {
        if (covering[i]) {
            out[n++] = whole[i] ? screen_area() : covered[i];
        }
    }
    return n;
}


bool planes_cover_all(void) {
    const lv_area_t all = screen_area();
    for (int i = 0; i < PLANES_MAX; i++) {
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


// ---- Areas ------------------------------------------------------------------------------------------------------

#define PIECES_MAX 28

static bool empty(const lv_area_t *a) {
    return a->x2 < a->x1 || a->y2 < a->y1;
}

bool planes_overlap(lv_area_t *out, const lv_area_t *a, const lv_area_t *b) {
    *out = (lv_area_t) {LV_MAX(a->x1, b->x1), LV_MAX(a->y1, b->y1), LV_MIN(a->x2, b->x2), LV_MIN(a->y2, b->y2)};
    return !empty(out);
}

// `r` less the rectangles in `skip`, into up to `max` rectangles; -1 if they do not fit
int planes_less(const lv_area_t *r, const lv_area_t *skip, int skip_n, lv_area_t *out, int max) {
    int n = 0;
    max = LV_MIN(max, PIECES_MAX);
    out[n++] = *r;
    for (int s = 0; s < skip_n; s++) {
        const lv_area_t *k = &skip[s];
        lv_area_t next[PIECES_MAX];
        int m = 0;
        for (int i = 0; i < n; i++) {
            const lv_area_t a = out[i];
            lv_area_t c;
            if (!planes_overlap(&c, &a, k)) {
                if (m >= max) return -1;
                next[m++] = a;
                continue;
            }
            const lv_area_t parts[4] = {
                {a.x1, a.y1, a.x2, c.y1 - 1},           // above
                {a.x1, c.y2 + 1, a.x2, a.y2},           // below
                {a.x1, c.y1, c.x1 - 1, c.y2},           // left
                {c.x2 + 1, c.y1, a.x2, c.y2},           // right
            };
            for (int p = 0; p < 4; p++) {
                if (!empty(&parts[p])) {
                    if (m >= max) return -1;
                    next[m++] = parts[p];
                }
            }
        }
        memcpy(out, next, sizeof(lv_area_t) * m);
        n = m;
    }
    return n;
}
