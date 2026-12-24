#include "line_edit.h"

#include <string.h>

#include "look.h"
#include "planes.h"
#include "words.h"

#define BLINK_MS 530
#define DOT "•"
#define DOT_N (sizeof DOT - 1)


static size_t next_letter(const char *s, size_t at) {
    at++;
    while (((unsigned char) s[at] & 0xC0) == 0x80) {
        at++;
    }
    return at;
}

static size_t letter_before(const char *s, size_t at) {
    do {
        at--;
    } while (at > 0 && ((unsigned char) s[at] & 0xC0) == 0x80);
    return at;
}


// Only the letters in view go to the labels: a long line laid out whole at every key would keep the screen waiting
static void put_part(lv_obj_t *label, const char *s, size_t n) {
    static char part[LINE_EDIT_MAX + 1];
    memcpy(part, s, n);
    part[n] = '\0';
    if (strcmp(lv_label_get_text(label), part) != 0) {
        lv_label_set_text(label, part);
    }
}


void line_edit_show(line_edit_t *l, const char *middle) {
    static char dots[LINE_EDIT_MAX + 1];
    const char *s = l->text;
    size_t n = strlen(s), at = l->at;
    if (l->secret) {
        n = LV_MIN(n, LINE_EDIT_MAX / DOT_N);
        for (size_t i = 0; i < n; i++) {
            memcpy(dots + i * DOT_N, DOT, DOT_N);
        }
        s = dots;
        n *= DOT_N;
        at *= DOT_N;
        dots[n] = '\0';
    }
    put_part(l->middle, middle, strlen(middle));
    lv_obj_update_layout(l->view);
    const int32_t room = lv_obj_get_width(l->view) - LINE_EDIT_CURSOR_W - 1;
    const int32_t before_w = words_width(l->font, s, at), w = before_w + words_width(l->font, middle, strlen(middle));
    int32_t after_w, left_out;
    const size_t after_n = words_fit(l->font, s + at, n - at, room, &after_w);
    l->from = LV_CLAMP(0, l->from, LV_MAX(0, w + after_w - room));      // no empty room at its end while there is more at its start
    l->from = LV_CLAMP(w - room, l->from, w);
    const size_t start = words_fit(l->font, s, at, l->from, &left_out);
    put_part(l->before, s + start, at - start);
    put_part(l->after, s + at, after_n);
    lv_obj_set_x(l->before, left_out - l->from);
    lv_obj_set_x(l->middle, before_w - l->from);
    lv_obj_set_x(l->cursor, w - l->from);
    lv_obj_set_x(l->after, w - l->from + LINE_EDIT_CURSOR_W);
    lv_obj_set_hidden(l->cursor, false);                // lit while you type
    lv_timer_reset(l->blink);
}


bool line_edit_insert(line_edit_t *l, const char *words) {
    const size_t n = strlen(l->text), more = strlen(words);
    if (n + more > l->max) {
        return false;
    }
    memmove(l->text + l->at + more, l->text + l->at, n - l->at + 1);
    memcpy(l->text + l->at, words, more);
    l->at += more;
    return true;
}


bool line_edit_key(line_edit_t *l, uint32_t key) {
    char *s = l->text;
    const size_t n = strlen(s);
    if (key == LV_KEY_BACKSPACE) {
        if (l->at > 0) {
            const size_t to = letter_before(s, l->at);
            memmove(s + to, s + l->at, n - l->at + 1);
            l->at = to;
        }
    } else if (key == LV_KEY_DEL) {
        if (l->at < n) {
            const size_t to = next_letter(s, l->at);
            memmove(s + l->at, s + to, n - to + 1);
        }
    } else if (key == LV_KEY_LEFT) {
        l->at = l->at > 0 ? letter_before(s, l->at) : 0;
    } else if (key == LV_KEY_RIGHT) {
        l->at = l->at < n ? next_letter(s, l->at) : n;
    } else {
        return false;
    }
    return true;
}


static void blink(lv_timer_t *t) {
    line_edit_t *l = lv_timer_get_user_data(t);
    if (!planes_cover_all() && lv_obj_is_visible(l->view)) {
        lv_obj_set_hidden(l->cursor, !lv_obj_is_hidden(l->cursor));
    }
}


static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *font, lv_color_t colour) {
    lv_obj_t *o = lv_label_create(parent);
    lv_obj_set_style_text_font(o, font, 0);
    lv_obj_set_style_text_color(o, colour, 0);
    lv_label_set_text(o, "");
    return o;
}

static lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    return o;
}


void line_edit_create(line_edit_t *l, lv_obj_t *parent, const lv_font_t *font, lv_color_t colour, char *s, size_t max) {
    *l = (line_edit_t) {.text = s, .max = LV_MIN(max, LINE_EDIT_MAX), .font = font};
    l->view = plain(parent);
    lv_obj_set_height(l->view, font->line_height);
    l->before = text(l->view, font, colour);
    l->after = text(l->view, font, colour);
    l->middle = text(l->view, font, C_CURSOR);
    lv_obj_set_style_text_decor(l->middle, LV_TEXT_DECOR_UNDERLINE, 0);
    l->cursor = plain(l->view);
    lv_obj_set_pos(l->cursor, 0, 6);
    lv_obj_set_size(l->cursor, LINE_EDIT_CURSOR_W, font->line_height - 12);
    lv_obj_set_style_bg_color(l->cursor, C_CURSOR, 0);
    lv_obj_set_style_bg_opa(l->cursor, LV_OPA_COVER, 0);
    l->blink = lv_timer_create(blink, BLINK_MS, l);
}
