#include "history_view.h"

#include "chat_feed.h"
#include "fonts.h"
#include "her.h"
#include "her_view.h"
#include "look.h"
#include "planes.h"
#include "words.h"

#define SIDE 120
#define ROW_W 1040
#define TEXT_W (ROW_W - 3)
#define THINKING_IN 19               // its edge and the space after that
#define TOP 84
#define BACK_W 260
#define BACK_H 76
#define GAP 8
#define BLOCK_GAP 14
#define SCROLL_KEY 150
#define SHOWN_MAX 128                // entries, a row each

static lv_obj_t *page, *list;
static lv_obj_t *rows[SHOWN_MAX];
static uint32_t rows_from, rows_end; // which entries have a row
static size_t last_n;                // how much of the last one it shows


// One entry of hers follows another without her name again
static bool hers(said_t k) {
    return k == SAID_HER || k == SAID_THINKING || k == SAID_TOOL;
}


static lv_obj_t *add_text(lv_obj_t *row, text_size_t size, lv_color_t colour, int32_t width, const said_entry_t *e) {
    lv_obj_t *l = words_create(row, font(size), colour, width, 0);
    words_show(l, e->text, e->n, e->n, true, 0);
    return l;
}


static void add_row(uint32_t i) {
    const said_entry_t *e = chat_feed_at(i), *before = i > chat_feed_first() ? chat_feed_at(i - 1) : NULL;
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_set_clickable(row, false);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(row, GAP, 0);
    rows[i % SHOWN_MAX] = row;
    if (e->kind == SAID_YOU || (hers(e->kind) && (before == NULL || !hers(before->kind)))) {
        char name[40] = "You";
        if (e->kind != SAID_YOU) {
            her_setting("name", name, sizeof name);
        }
        lv_obj_set_style_pad_top(row, BLOCK_GAP, 0);
        lv_obj_t *l = lv_label_create(row);
        lv_obj_set_style_text_font(l, font(TEXT_22), 0);
        lv_obj_set_style_text_color(l, e->kind == SAID_YOU ? C_YOU_TEXT : C_HER_TEXT, 0);
        lv_label_set_text(l, name);
    }
    switch (e->kind) {
        case SAID_YOU: add_text(row, TEXT_26, C_TEXT, TEXT_W, e); break;
        case SAID_HER: add_text(row, TEXT_26, e->withdrawn ? C_NOTE : C_TEXT, TEXT_W, e); break;
        case SAID_TOOL: add_text(row, TEXT_22, C_TOOL, TEXT_W, e); break;
        case SAID_THINKING: {
            lv_obj_t *l = add_text(row, TEXT_22, C_THINKING, TEXT_W - THINKING_IN, e);
            lv_obj_set_width(l, ROW_W);
            lv_obj_set_style_border_side(l, LV_BORDER_SIDE_LEFT, 0);
            lv_obj_set_style_border_width(l, 3, 0);
            lv_obj_set_style_border_color(l, C_THINKING_EDGE, 0);
            lv_obj_set_style_pad_left(l, THINKING_IN - 3, 0);
            break;
        }
        default: add_text(row, TEXT_22, C_NOTE, TEXT_W, e); break;
    }
    last_n = e->n;
}


static void to_end(void) {
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list, LV_COORD_MAX, LV_ANIM_OFF);
}


// The rows from entry `from` on, made anew
static void make_rows(uint32_t from) {
    const uint32_t end = chat_feed_end();
    for (uint32_t i = rows_end; i > from; i--) {
        lv_obj_delete(rows[(i - 1) % SHOWN_MAX]);
    }
    rows_end = from;
    for (; rows_end < end; rows_end++) {
        if (rows_end - rows_from == SHOWN_MAX) {
            lv_obj_delete(rows[rows_from++ % SHOWN_MAX]);
        }
        add_row(rows_end);
    }
}


static void close_it(void) {
    lv_obj_set_hidden(page, true);
    lv_obj_clean(list);
    rows_from = rows_end = 0;
    planes_cover_screen(PLANE_HISTORY, false);
}

static void back(lv_event_t *e) {
    (void) e;
    close_it();
}


void history_view_open(void) {
    if (history_view_shown()) {
        return;
    }
    const lv_image_dsc_t *under = her_view_dimmed();
    lv_obj_set_style_bg_image_src(page, under, 0);
    lv_obj_set_hidden(page, false);
    planes_cover_screen(PLANE_HISTORY, true);
    const uint32_t end = chat_feed_end(), first = chat_feed_first();
    rows_from = rows_end = end - first > SHOWN_MAX ? end - SHOWN_MAX : first;
    make_rows(rows_from);
    to_end();
}


bool history_view_shown(void) {
    return !lv_obj_is_hidden(page);
}


void history_view_key(uint32_t key) {
    if (key == LV_KEY_ESC) {
        close_it();
    } else if (key == LV_KEY_UP || key == LV_KEY_DOWN) {
        lv_obj_scroll_by_bounded(list, 0, key == LV_KEY_UP ? SCROLL_KEY : -SCROLL_KEY, LV_ANIM_ON);
    }
}


void history_view_tick(void) {
    if (!history_view_shown()) {
        return;
    }
    const uint32_t end = chat_feed_end();
    const said_entry_t *e = end > 0 ? chat_feed_at(end - 1) : NULL;
    if (e == NULL || (end == rows_end && e->n == last_n)) {
        return;
    }
    const bool at_end = lv_obj_get_scroll_bottom(list) <= 4;
    uint32_t from = rows_end > end ? end : rows_end;    // the last one may have grown, or turned out to be another kind
    from = from > rows_from ? from - 1 : rows_from;
    make_rows(from);
    if (at_end) {
        to_end();
    }
}


void history_view_create(lv_obj_t *screen) {
    page = lv_obj_create(screen);
    lv_obj_remove_style_all(page);
    lv_obj_set_scrollable(page, false);
    lv_obj_set_size(page, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(page, lv_color_hex(C_DIM), 0);
    lv_obj_set_style_bg_opa(page, LV_OPA_COVER, 0);
    lv_obj_set_clickable(page, true);                   // a finger there is not one on what is under it
    lv_obj_set_hidden(page, true);

    list = lv_obj_create(page);
    lv_obj_remove_style_all(list);
    lv_obj_set_pos(list, SIDE, TOP);                     // no wider than the text: all of it is drawn again as it scrolls
    lv_obj_set_size(list, ROW_W, 720 - TOP);
    lv_obj_set_style_pad_bottom(list, 24, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, GAP, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);

    lv_obj_t *button = lv_obj_create(page);
    lv_obj_remove_style_all(button);
    lv_obj_set_scrollable(button, false);
    lv_obj_set_size(button, BACK_W, BACK_H);
    lv_obj_set_clickable(button, true);
    lv_obj_add_event_cb(button, back, LV_EVENT_CLICKED, NULL);
    lv_obj_t *sign = lv_label_create(button);
    lv_obj_set_style_text_font(sign, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(sign, C_TEXT, 0);
    lv_label_set_text(sign, LV_SYMBOL_LEFT);
    lv_obj_align(sign, LV_ALIGN_LEFT_MID, 44, 0);
    lv_obj_t *title = lv_label_create(button);
    lv_obj_set_style_text_font(title, font(TEXT_30), 0);
    lv_obj_set_style_text_color(title, C_TEXT, 0);
    lv_label_set_text(title, "History");
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 86, 0);
}
