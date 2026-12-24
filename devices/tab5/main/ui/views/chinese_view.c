#include "chinese_view.h"

#include <ctype.h>
#include <string.h>

#include "chinese.h"
#include "fonts.h"
#include "look.h"
#include "pinyin.h"
#include "words.h"

// As in the mockup (docs/developments_plans/ADR-015-tab5/mockup/3_typing.png)
#define BAR_X 84
#define BAR_Y 576
#define BAR_H 62
#define BAR_W_MAX 1172
#define BAR_RADIUS 14
#define BAR_PAD 12
#define CELL_H 52
#define CELL_PAD 16
#define CELL_RADIUS 10
#define NUMBER_GAP 8
#define MORE_W 44

#define CELLS 5
#define KNOWN_MAX 200               // of what the letters can mean, looked through for characters the font has
#define PAGES_MAX 40

static struct {
    lv_obj_t *bar, *cell[CELLS], *number[CELLS], *word[CELLS], *more;
    int which[KNOWN_MAX];           // the engine's candidates that are offered
    int known, next;                // how many, and the engine's next one to look at
    bool all;                       // it has no more
    int from[PAGES_MAX];            // the first of each page
    int page, cells;
} bar;

static void (*insert_cb)(const char *words);
static void (*changed_cb)(void);


static bool font_has(const char *s) {
    const lv_font_t *f = font(TEXT_30);
    while (*s != '\0') {
        const unsigned char c = (unsigned char) *s;
        const int more = c < 0xC0 ? 0 : c < 0xE0 ? 1 : 2;
        uint32_t v = more == 0 ? c : c & (0x3F >> more);
        s++;
        for (int i = 0; i < more && *s != '\0'; i++) {
            v = v << 6 | ((unsigned char) *s++ & 0x3F);
        }
        lv_font_glyph_dsc_t g;
        if (!lv_font_get_glyph_dsc(f, &g, v, 0) || g.is_placeholder || g.resolved_font != f) {
            return false;
        }
    }
    return true;
}


// The i-th one offered, in `words`; false: there is none
static bool offered(int i, char *words, size_t size) {
    while (bar.known <= i && !bar.all && bar.known < KNOWN_MAX) {
        if (!pinyin_candidate(bar.next, words, size)) {
            bar.all = true;
        } else if (font_has(words)) {
            bar.which[bar.known++] = bar.next;
        }
        bar.next++;
    }
    return i < bar.known && pinyin_candidate(bar.which[i], words, size);
}


static void show_page(void) {
    char words[PINYIN_WORDS_MAX];
    int32_t x = BAR_PAD;
    bar.cells = 0;
    for (int i = 0; i < CELLS; i++) {
        bool fits = i == bar.cells && offered(bar.from[bar.page] + i, words, sizeof words);
        const int32_t number_w = words_width(font(TEXT_22), "0", 1);
        const int32_t w = fits ? CELL_PAD + number_w + NUMBER_GAP + words_width(font(TEXT_30), words, strlen(words)) + CELL_PAD : 0;
        fits = fits && (i == 0 || x + w <= BAR_W_MAX - MORE_W - BAR_PAD);
        lv_obj_set_hidden(bar.cell[i], !fits);
        if (!fits) {
            continue;
        }
        lv_label_set_text(bar.word[i], words);
        lv_obj_set_pos(bar.cell[i], x, (BAR_H - CELL_H) / 2);
        lv_obj_set_width(bar.cell[i], w);
        x += w;
        bar.cells++;
    }
    const bool more = bar.cells > 0 && offered(bar.from[bar.page] + bar.cells, words, sizeof words);
    lv_obj_set_hidden(bar.more, !more);
    lv_obj_set_x(bar.more, x);
    lv_obj_set_hidden(bar.bar, bar.cells == 0);
    lv_obj_set_width(bar.bar, LV_MIN(x + (more ? MORE_W : 0) + BAR_PAD, BAR_W_MAX));
}


// The letters or the picks are others: what they can mean is asked again
static void look_again(void) {
    bar.known = bar.next = bar.page = 0;
    bar.from[0] = 0;
    bar.all = false;
    show_page();
    changed_cb();
}


static void turn_page(bool on) {
    char words[PINYIN_WORDS_MAX];
    if (on && bar.page + 1 < PAGES_MAX && bar.cells > 0 && offered(bar.from[bar.page] + bar.cells, words, sizeof words)) {
        bar.from[bar.page + 1] = bar.from[bar.page] + bar.cells;
        bar.page++;
        show_page();
    } else if (!on && bar.page > 0) {
        bar.page--;
        show_page();
    }
}


static void as_letters(void) {
    char letters[PINYIN_WORDS_MAX];
    pinyin_letters(letters, sizeof letters);
    pinyin_clear();
    insert_cb(letters);
    look_again();
}


// The i-th on the page
static void pick(int i) {
    char words[PINYIN_WORDS_MAX];
    if (i >= bar.cells) {
        return;
    }
    if (pinyin_pick(bar.which[bar.from[bar.page] + i], words, sizeof words)) {
        insert_cb(words);
    }
    look_again();
}


static void tapped(lv_event_t *e) {
    pick((int) (intptr_t) lv_event_get_user_data(e));
}

static void tapped_more(lv_event_t *e) {
    (void) e;
    turn_page(true);
}


// The mark a key makes in Chinese; NULL: the same as in English
static const char *mark(uint32_t key) {
    static bool quote, single;
    switch (key) {
        case ',': return "，";
        case '.': return "。";
        case '?': return "？";
        case '!': return "！";
        case ':': return "：";
        case ';': return "；";
        case '(': return "（";
        case ')': return "）";
        case '<': return "《";
        case '>': return "》";
        case '\\': return "、";
        case '"': quote = !quote; return quote ? "“" : "”";
        case '\'': single = !single; return single ? "‘" : "’";
        default: return NULL;
    }
}


bool chinese_view_key(uint32_t key) {
    const bool typing = pinyin_typing();
    if ((key >= 'a' && key <= 'z') || (typing && (key == '\'' || (key >= 'A' && key <= 'Z')))) {
        char words[PINYIN_WORDS_MAX];
        pinyin_add((char) tolower((int) key), words, sizeof words);
        if (words[0] != '\0') {
            insert_cb(words);
        }
        look_again();
        return true;
    }
    if (typing) {
        if (key == LV_KEY_BACKSPACE) {
            pinyin_back();
            look_again();
        } else if (key == LV_KEY_ENTER || (key == ' ' && bar.cells == 0)) {
            as_letters();
        } else if (key == ' ') {
            pick(0);
        } else if (key >= '1' && key < '1' + CELLS) {
            pick((int) (key - '1'));
        } else if (key == LV_KEY_LEFT || key == LV_KEY_RIGHT) {
            turn_page(key == LV_KEY_RIGHT);
        } else if (key == LV_KEY_ESC) {
            pinyin_clear();
            look_again();
        } else if (key > ' ' && key < 127 && !(key >= '0' && key <= '9')) {
            // A mark ends it: the first is taken, then the mark
            pick(0);
            if (pinyin_typing()) {
                as_letters();
            }
            const char m[2] = {(char) key, '\0'}, *zh = mark(key);
            insert_cb(zh != NULL ? zh : m);
        }
        return true;
    }
    const char *zh = mark(key);
    if (zh != NULL) {
        insert_cb(zh);
        return true;
    }
    return false;
}


void chinese_view_switch(void) {
    if (!chinese_ready()) {
        return;
    }
    if (pinyin_typing()) {
        as_letters();
    }
    chinese_switch();
    changed_cb();
}


lv_obj_t *chinese_view_bar(void) {
    return bar.bar;
}


static lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *f, lv_color_t colour, const char *s) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, colour, 0);
    lv_label_set_text(l, s);
    return l;
}


void chinese_view_create(lv_obj_t *screen, void (*insert)(const char *words), void (*changed)(void)) {
    insert_cb = insert;
    changed_cb = changed;
    bar.bar = plain(screen);
    lv_obj_set_pos(bar.bar, BAR_X, BAR_Y);
    lv_obj_set_height(bar.bar, BAR_H);
    lv_obj_set_style_radius(bar.bar, BAR_RADIUS, 0);
    lv_obj_set_style_bg_color(bar.bar, C_LINE, 0);
    lv_obj_set_style_bg_opa(bar.bar, LV_OPA_COVER, 0);
    lv_obj_set_clickable(bar.bar, true);                // a finger beside a word is not one on the box
    lv_obj_set_hidden(bar.bar, true);
    for (int i = 0; i < CELLS; i++) {
        const char number[2] = {(char) ('1' + i), '\0'};
        lv_obj_t *c = bar.cell[i] = plain(bar.bar);
        lv_obj_set_height(c, CELL_H);
        lv_obj_set_style_radius(c, CELL_RADIUS, 0);
        lv_obj_set_clickable(c, true);
        lv_obj_add_event_cb(c, tapped, LV_EVENT_CLICKED, (void *) (intptr_t) i);
        if (i == 0) {                                   // what Space takes
            lv_obj_set_style_bg_color(c, C_CURSOR, 0);
            lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        }
        bar.number[i] = label(c, font(TEXT_22), i == 0 ? C_HER_TEXT : C_HINT, number);
        lv_obj_align(bar.number[i], LV_ALIGN_LEFT_MID, CELL_PAD, 2);
        bar.word[i] = label(c, font(TEXT_30), i == 0 ? C_TEXT : C_LINE_TEXT, "");
        lv_obj_align(bar.word[i], LV_ALIGN_LEFT_MID, CELL_PAD + words_width(font(TEXT_22), "0", 1) + NUMBER_GAP, 0);
    }
    bar.more = plain(bar.bar);
    lv_obj_set_pos(bar.more, 0, (BAR_H - CELL_H) / 2);
    lv_obj_set_size(bar.more, MORE_W, CELL_H);
    lv_obj_set_clickable(bar.more, true);
    lv_obj_add_event_cb(bar.more, tapped_more, LV_EVENT_CLICKED, NULL);
    lv_obj_center(label(bar.more, &lv_font_montserrat_28, C_HINT, LV_SYMBOL_RIGHT));
}
