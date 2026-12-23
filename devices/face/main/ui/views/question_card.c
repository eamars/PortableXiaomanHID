#include "question_card.h"

#include <stdio.h>
#include <string.h>

#include "display_shape.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_timer.h"
#include "over_her.h"
#include "questions.h"
#include "ui_theme.h"
#include "wifi.h"

#define TAG "QuestionCard"
#define TICK_MS 200
#define RADIUS 18
#define PAD 14
#define BUTTON_H 52
#define GAP 8

LV_FONT_DECLARE(font_bubble_20)   // her speech's font: Chinese too

#define BAR_H 6
#define BAR_STEPS 1000

static lv_obj_t *card, *bar;
static uint32_t shown_id, shown_version;
static int32_t shown_w, shown_h;
static bool shown;


static void answer_cb(lv_event_t *e) {
    const char *answer = lv_label_get_text(lv_obj_get_child(lv_event_get_target_obj(e), 0));
    char err[96];
    if (!questions_answer(shown_id, answer, "on the screen", err, sizeof err)) {
        ESP_LOGW(TAG, "Answer not taken: %s", err);
    }
}


// The card for question q, at the bottom of a screen w x h: her question and its answers, two a row in landscape; for
// a typed answer, where to give it. Returns its time's bar
static lv_obj_t *build_into(lv_obj_t *card, const question_t *q, int32_t w, int32_t h) {
    lv_obj_clean(card);
    lv_obj_set_width(card, w - 2 * DISPLAY_MARGIN_PX);
    lv_obj_t *text = lv_label_create(card);
    lv_obj_set_width(text, lv_pct(100));
    lv_obj_set_style_text_font(text, &font_bubble_20, 0);
    lv_obj_set_style_text_color(text, lv_color_hex(0x262030), 0);
    lv_label_set_text(text, q->text);
    if (q->n == 0) {
        lv_obj_t *where = lv_label_create(card);
        lv_obj_set_width(where, lv_pct(100));
        lv_obj_set_style_text_font(where, &font_bubble_20, 0);
        lv_obj_set_style_text_color(where, lv_color_hex(0x6a6470), 0);
        lv_label_set_text_fmt(where, "Answer at %s.local/chat", wifi_name());
    }
    const bool two = w > h && q->n > 1;
    for (int i = 0; i < q->n; i++) {
        lv_obj_t *b = ui_button_create(card, i == q->preferred ? UI_LOOK_ACTION : UI_LOOK_NEUTRAL);   // hers in orange
        lv_obj_set_size(b, two ? (w - 2 * DISPLAY_MARGIN_PX - 2 * PAD - GAP) / 2 : lv_pct(100), BUTTON_H);
        lv_obj_t *l = ui_label_create(b, &font_bubble_20);
        lv_obj_set_width(l, lv_pct(100));
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_label_set_text(l, q->answers[i]);
        lv_obj_add_event_cb(b, answer_cb, LV_EVENT_SHORT_CLICKED, NULL);
    }
    // Its time, running out: full when asked, empty when it ends
    lv_obj_t *bar = lv_bar_create(card);
    lv_obj_set_size(bar, lv_pct(100), BAR_H);
    lv_bar_set_range(bar, 0, BAR_STEPS);
    lv_obj_set_style_bg_color(bar, lv_color_hex(0xe4e0dc), LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, UI_COLOUR_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_radius(bar, BAR_H / 2, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, BAR_H / 2, LV_PART_INDICATOR);
    lv_obj_update_layout(card);
    lv_obj_align(card, LV_ALIGN_BOTTOM_MID, 0, -DISPLAY_MARGIN_PX);
    lv_obj_update_layout(card);
    return bar;
}

static void build(const question_t *q, int32_t w, int32_t h) {
    bar = build_into(card, q, w, h);
}


static void style_card(lv_obj_t *c) {
    lv_obj_remove_style_all(c);
    lv_obj_set_height(c, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(c, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, RADIUS, 0);
    lv_obj_set_style_pad_all(c, PAD, 0);
    lv_obj_set_style_pad_row(c, GAP, 0);
    lv_obj_set_style_pad_column(c, GAP, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_scrollable(c, false);
}


// Whether q's card fits the screen turned either way (it may turn while q is open): built off the screen, as it would
// be shown, its height and each answer's words measured. Called by the questions service when she asks
static bool fits(const question_t *q, char *err, size_t err_size) {
    if (!lvgl_port_lock(2000)) {
        return true;                     // the screen too busy to measure: taken, as before this check
    }
    lv_display_t *d = lv_display_get_default();
    const int32_t a = lv_display_get_horizontal_resolution(d), b = lv_display_get_vertical_resolution(d);
    const int32_t wide = a > b ? a : b, narrow = a > b ? b : a;
    lv_obj_t *trial = lv_obj_create(lv_obj_get_parent(card));
    style_card(trial);
    bool ok = true;
    for (int turn = 0; turn < 2 && ok; turn++) {
        const int32_t w = turn == 0 ? wide : narrow, h = turn == 0 ? narrow : wide;
        const char *how = turn == 0 ? "landscape" : "portrait";
        build_into(trial, q, w, h);
        lv_obj_set_pos(trial, -2 * wide, 0);          // never drawn
        lv_obj_update_layout(trial);
        for (uint32_t i = 0; i < lv_obj_get_child_count(trial) && ok; i++) {
            lv_obj_t *button = lv_obj_get_child(trial, (int32_t) i);
            if (!lv_obj_check_type(button, &lv_button_class)) {
                continue;
            }
            lv_obj_t *words = lv_obj_get_child(button, 0);
            if (lv_obj_get_height(words) > lv_obj_get_height(button)) {     // two lines, over its padding
                snprintf(err, err_size, "the answer \"%s\" is too long for its button with the screen turned %s: "
                         "two short lines fit", lv_label_get_text(words), how);
                ok = false;
            }
        }
        const int32_t over = lv_obj_get_height(trial) - (h - 2 * DISPLAY_MARGIN_PX);
        if (ok && over > 0) {
            const int32_t line = lv_font_get_line_height(&font_bubble_20);
            const int lines = (int) ((over + line - 1) / line);
            snprintf(err, err_size, "the card is %d line%s too tall for the screen turned %s: shorten the question",
                     lines, lines == 1 ? "" : "s", how);
            ok = false;
        }
    }
    lv_obj_delete(trial);
    lvgl_port_unlock();
    return ok;
}


// Shows the first open question, unless the menu or a page covers the screen: then it waits, and shows when they
// close. It covers her opaquely but for its rounded corners
static void tick_cb(lv_timer_t *t) {
    (void) t;
    question_t q;
    const bool any = questions_first(&q);
    const bool want = any && !planes_cover_all();
    lv_display_t *d = lv_display_get_default();
    const int32_t w = lv_display_get_horizontal_resolution(d), h = lv_display_get_vertical_resolution(d);
    const uint32_t v = questions_version();
    if (want && (!shown || q.id != shown_id || v != shown_version || w != shown_w || h != shown_h)) {
        build(&q, w, h);
        shown_id = q.id;
        shown_version = v;
        shown_w = w;
        shown_h = h;
        lv_obj_set_hidden(card, false);
        shown = true;
        lv_area_t a;
        lv_obj_get_coords(card, &a);
        const lv_area_t inner = {a.x1 + 6, a.y1 + 6, a.x2 - 6, a.y2 - 6};
        planes_cover(PLANE_CARD, &inner);
    } else if (!want && shown) {
        lv_obj_set_hidden(card, true);
        planes_cover(PLANE_CARD, NULL);
        shown = false;
    }
    if (shown) {
        questions_seen(shown_id);
        const int64_t left = q.deadline_us - esp_timer_get_time();
        const int64_t all = (int64_t) q.seconds * 1000000;
        lv_bar_set_value(bar, (int32_t) (left <= 0 ? 0 : left >= all ? BAR_STEPS : left * BAR_STEPS / all), LV_ANIM_OFF);
    }
}


void question_card_create(lv_obj_t *screen) {
    card = lv_obj_create(screen);
    style_card(card);
    lv_obj_set_clickable(card, true);    // a tap on the card is not a touch on her
    lv_obj_set_hidden(card, true);
    lv_timer_create(tick_cb, TICK_MS, NULL);
    questions_set_fit_check(fits);
}
