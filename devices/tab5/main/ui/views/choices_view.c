#include "choices_view.h"

#include <string.h>

#include "esp_timer.h"
#include "fonts.h"
#include "look.h"
#include "words.h"

// As in the mockup (docs/developments_plans/ADR-015-tab5/mockup/4_choices.png); four stand closer than three
#define X 560
#define W 640
#define H 72
#define STEP 92
#define LAST_Y 296
#define FOUR_H 68
#define FOUR_STEP 76
#define FOUR_LAST_Y 312
#define RADIUS 16
#define PAD 24
#define PICK_EDGE 3
#define TIME_H 4
#define TIME_EVERY_MS 200

static struct {
    lv_obj_t *area, *one[QUESTION_ANSWERS], *words[QUESTION_ANSWERS], *time;
    int n, at;                      // how many, and the one the arrows are on; -1: none yet
    int64_t deadline_us;
    int32_t seconds;
} view;

static void (*picked_cb)(const char *answer);


static void mark(int at) {
    view.at = at;
    for (int i = 0; i < view.n; i++) {
        lv_obj_set_style_bg_color(view.one[i], i == at ? C_CURSOR : C_BOX, 0);
    }
}


static void tapped(lv_event_t *e) {
    picked_cb(lv_label_get_text(view.words[(intptr_t) lv_event_get_user_data(e)]));
}


static void show_time(lv_timer_t *t) {
    (void) t;
    if (view.n > 0) {
        const int64_t left = view.deadline_us - esp_timer_get_time(), all = (int64_t) view.seconds * 1000000;
        lv_obj_set_width(view.time, (int32_t) (LV_CLAMP(0, left, all) * (W - 2 * RADIUS) / all));
    }
}


void choices_view_show(const question_t *q) {
    view.n = q != NULL ? q->n : 0;
    lv_obj_set_hidden(view.area, view.n == 0);
    if (view.n == 0) {
        return;
    }
    const bool four = view.n == QUESTION_ANSWERS;
    const int32_t h = four ? FOUR_H : H, step = four ? FOUR_STEP : STEP, last = four ? FOUR_LAST_Y : LAST_Y;
    lv_obj_set_pos(view.area, X, last - (view.n - 1) * step);
    lv_obj_set_size(view.area, W, (view.n - 1) * step + h);
    for (int i = 0; i < QUESTION_ANSWERS; i++) {
        lv_obj_set_hidden(view.one[i], i >= view.n);
        if (i >= view.n) {
            continue;
        }
        const bool hers = i == q->preferred;
        lv_label_set_text(view.words[i], q->answers[i]);
        lv_obj_set_pos(view.one[i], 0, i * step);
        lv_obj_set_height(view.one[i], h);
        lv_obj_set_style_border_width(view.one[i], hers ? PICK_EDGE : 1, 0);
        lv_obj_set_style_border_color(view.one[i], hers ? C_YOU_TEXT : C_BOX_EDGE, 0);
        if (hers || (q->preferred < 0 && i == view.n - 1)) {
            lv_obj_set_parent(view.time, view.one[i]);
            lv_obj_align(view.time, LV_ALIGN_BOTTOM_LEFT, RADIUS - (hers ? PICK_EDGE : 1), -5);
        }
    }
    view.deadline_us = q->deadline_us;
    view.seconds = q->seconds;
    mark(-1);
    show_time(NULL);
}


bool choices_view_key(uint32_t key) {
    if (view.n == 0) {
        return false;
    }
    if (key == LV_KEY_DOWN) {
        mark(view.at < 0 ? 0 : LV_MIN(view.at + 1, view.n - 1));
    } else if (key == LV_KEY_UP) {
        mark(view.at < 0 ? view.n - 1 : LV_MAX(view.at - 1, 0));
    } else if (key == LV_KEY_ENTER && view.at >= 0) {
        picked_cb(lv_label_get_text(view.words[view.at]));
    } else {
        return false;
    }
    return true;
}


lv_obj_t *choices_view_area(void) {
    return view.area;
}


bool choices_view_fits(const char *answer) {
    return words_width(font(TEXT_30), answer, strlen(answer)) <= W - 2 * PAD;
}


static lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}


void choices_view_create(lv_obj_t *screen, void (*picked)(const char *answer)) {
    picked_cb = picked;
    view.area = plain(screen);
    lv_obj_set_clickable(view.area, false);
    lv_obj_set_hidden(view.area, true);
    for (int i = 0; i < QUESTION_ANSWERS; i++) {
        lv_obj_t *o = view.one[i] = plain(view.area);
        lv_obj_set_width(o, W);
        lv_obj_set_style_radius(o, RADIUS, 0);
        lv_obj_set_style_bg_color(o, C_BOX, 0);
        lv_obj_set_style_bg_color(o, C_CURSOR, LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_clickable(o, true);
        lv_obj_add_event_cb(o, tapped, LV_EVENT_CLICKED, (void *) (intptr_t) i);
        lv_obj_t *l = view.words[i] = lv_label_create(o);
        lv_obj_set_style_text_font(l, font(TEXT_30), 0);
        lv_obj_set_style_text_color(l, C_TEXT, 0);
        lv_obj_center(l);
    }
    view.time = plain(view.one[0]);
    lv_obj_set_clickable(view.time, false);
    lv_obj_set_height(view.time, TIME_H);
    lv_obj_set_style_radius(view.time, TIME_H / 2, 0);
    lv_obj_set_style_bg_color(view.time, C_YOU_TEXT, 0);
    lv_obj_set_style_bg_opa(view.time, LV_OPA_COVER, 0);
    lv_timer_create(show_time, TIME_EVERY_MS, NULL);
}
