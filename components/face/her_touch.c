#include "her_touch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "events.h"
#include "face_pack.h"

#define TAG "HerTouch"

// A finger that moves less than STROKE_PX is a tap, or held HOLD_MS a hold; taps on one place with less than TAPS_GAP_MS
// between them are told together
#define STROKE_PX 24
#define HOLD_MS 700
#define TAPS_GAP_MS 700

static her_touch_layout_t layout_now;
static volatile uint32_t last_touch_ms;

static struct {                     // the finger on her now
    bool down;
    lv_point_t start, last;
    int32_t travel;                 // px, the farthest it went from where it began
    uint32_t since;
} finger;

static struct {                     // taps not told yet: on one place, how many, the last one's time
    const char *place;
    unsigned n;
    uint32_t last;
} taps;

static void tell_taps(void);


// Her map for a layout (`<layout>/touch` in her pack, made by touch_map.py): the screen in squares of `cell` px, each a
// place on her in words
#define PLACES_MAX 32
static struct {
    char of[16];                    // the layout it is for
    char *text;                     // its text, ours: the places point into it
    const char *places[PLACES_MAX];
    unsigned places_n;
    uint8_t *cells;
    int cell, w, h;
} touch_map;


static bool load_touch_map(void) {
    int w, h;
    const char *layout = layout_now(&w, &h);
    if (strcmp(touch_map.of, layout) == 0) {
        return touch_map.cells != NULL;
    }
    tell_taps();                    // its place is a name in the map that goes
    free(touch_map.text);
    free(touch_map.cells);
    memset(&touch_map, 0, sizeof touch_map);
    snprintf(touch_map.of, sizeof touch_map.of, "%s", layout);
    char key[32];
    snprintf(key, sizeof key, "%s/touch", layout);
    const face_image_t *t = face_pack_find(key);
    if (t == NULL) {
        return false;
    }
    const size_t n = t->dsc.data_size;
    touch_map.text = heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM);
    if (touch_map.text == NULL) {
        return false;
    }
    memcpy(touch_map.text, t->dsc.data, n);
    touch_map.text[n] = '\0';
    char *save = NULL;
    int row = 0;
    for (char *line = strtok_r(touch_map.text, "\n", &save); line != NULL; line = strtok_r(NULL, "\n", &save)) {
        if (strncmp(line, "cell ", 5) == 0) {
            touch_map.cell = atoi(line + 5);
            if (touch_map.cell <= 0) {
                break;
            }
            touch_map.w = (w + touch_map.cell - 1) / touch_map.cell;
            touch_map.h = (h + touch_map.cell - 1) / touch_map.cell;
            touch_map.cells = heap_caps_calloc((size_t) touch_map.w * touch_map.h, 1, MALLOC_CAP_SPIRAM);
        } else if (strncmp(line, "place ", 6) == 0 && touch_map.places_n < PLACES_MAX) {
            touch_map.places[touch_map.places_n++] = line + 6;
        } else if (strncmp(line, "row ", 4) == 0 && touch_map.cells != NULL && row < touch_map.h) {
            int x = 0;
            char *s = line + 4, *end;
            for (;;) {
                const long place = strtol(s, &end, 10);
                if (end == s) {
                    break;
                }
                const long count = strtol(end, &s, 10);
                if (s == end || place < 0 || (unsigned long) place >= touch_map.places_n) {
                    break;
                }
                for (long i = 0; i < count && x < touch_map.w; i++) {
                    touch_map.cells[row * touch_map.w + x++] = (uint8_t) place;
                }
            }
            row++;
        }
    }
    if (touch_map.cells == NULL || touch_map.places_n == 0) {
        ESP_LOGW(TAG, "Her touch map for %s can't be read", layout);
        free(touch_map.cells);
        touch_map.cells = NULL;
        return false;
    }
    return true;
}


// Where on her a point of the screen is, in words ("your left cheek")
static const char *place_at(lv_point_t p) {
    if (!load_touch_map()) {
        return "your screen";
    }
    const int x = LV_CLAMP(0, p.x / touch_map.cell, touch_map.w - 1);
    const int y = LV_CLAMP(0, p.y / touch_map.cell, touch_map.h - 1);
    return touch_map.places[touch_map.cells[y * touch_map.w + x]];
}


static void tell_taps(void) {
    if (taps.n == 0) {
        return;
    }
    if (taps.n == 1) {
        events_add("someone tapped %s", taps.place);
    } else if (taps.n == 2) {
        events_add("someone tapped %s twice", taps.place);
    } else {
        events_add("someone tapped %s %u times", taps.place, taps.n);
    }
    taps.n = 0;
}


// A touch made: from `start` to `end`, the finger `travel` px at most from where it began, `ms` long
static void touched(lv_point_t start, lv_point_t end, int32_t travel, uint32_t ms, uint32_t now) {
    last_touch_ms = now;
    if (travel < STROKE_PX && ms < HOLD_MS) {
        const char *place = place_at(start);
        if (taps.n > 0 && (taps.place != place || now - taps.last >= TAPS_GAP_MS)) {
            tell_taps();
        }
        taps.place = place;
        taps.n++;
        taps.last = now;
        return;
    }
    tell_taps();
    if (travel < STROKE_PX) {
        const unsigned s = (ms + 500) / 1000;
        events_add("someone held a finger on %s for %u second%s", place_at(start), s ? s : 1, s > 1 ? "s" : "");
        return;
    }
    const char *from = place_at(start), *to = place_at(end);
    if (from == to) {
        events_add("someone stroked %s", from);
    } else {
        events_add("someone stroked you from %s to %s", from, to);
    }
}


static void event_cb(lv_event_t *e) {
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    const uint32_t now = lv_tick_get();
    last_touch_ms = now;
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        finger.down = true;
        finger.start = finger.last = p;
        finger.travel = 0;
        finger.since = now;
        break;
    case LV_EVENT_PRESSING: {
        if (!finger.down) {
            break;
        }
        finger.last = p;
        const int32_t d = LV_MAX(abs(p.x - finger.start.x), abs(p.y - finger.start.y));
        finger.travel = LV_MAX(finger.travel, d);
        break;
    }
    default:                        // released, or lost
        if (finger.down) {
            finger.down = false;
            touched(finger.start, finger.last, finger.travel, now - finger.since, now);
        }
        break;
    }
}


void her_touch_watch(lv_obj_t *obj, her_touch_layout_t layout) {
    layout_now = layout;
    lv_obj_add_event_cb(obj, event_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(obj, event_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(obj, event_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(obj, event_cb, LV_EVENT_PRESS_LOST, NULL);
}

void her_touch_unwatch(lv_obj_t *obj) {
    lv_obj_remove_event_cb(obj, event_cb);
}


void her_touch_tick(uint32_t now) {
    if (taps.n > 0 && now - taps.last >= TAPS_GAP_MS) {
        tell_taps();
    }
}


void her_touch_made(lv_point_t from, lv_point_t to, uint32_t ms) {
    touched(from, to, LV_MAX(abs(to.x - from.x), abs(to.y - from.y)), ms, lv_tick_get());
}


uint32_t her_touch_ago_ms(void) {
    return last_touch_ms == 0 ? UINT32_MAX : lv_tick_get() - last_touch_ms;
}
