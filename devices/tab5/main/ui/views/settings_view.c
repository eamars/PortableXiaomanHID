#include "settings_view.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "events.h"
#include "fonts.h"
#include "line_edit.h"
#include "look.h"
#include "planes.h"
#include "screen.h"
#include "settings.h"
#include "wifi.h"

// As in the mockup (docs/developments_plans/ADR-015-tab5/mockup/7_settings.png to 10)
#define X 560
#define Y 24
#define W 696
#define H 672
#define RADIUS 18
#define HEAD_H 76
#define SIDE 30
#define TABS_X 22
#define TAB_H 52
#define TAB_PAD 24
#define TAB_GAP 8
#define ROWS_X 12
#define ROWS_W (W - 2 * ROWS_X)
#define ROWS_Y 148                  // under the tabs; without them right under the head
#define ROW_H 64
#define ROW_PAD 18
#define ROW_RADIUS 12
#define VALUE_GAP 24
#define ARROW_W 32
#define SWITCH_W 62
#define SWITCH_H 34
#define KNOB 26
#define FIELD_H 62
#define BUTTON_RADIUS 14
#define CODE_SIZE 340
#define CODE_EDGE 16

#define PAGES_MAX 6
#define ROWS_MAX 32
#define VALUE_MAX 160
#define OPTIONS_MAX 640
#define TYPED_MAX 127               // what a change takes
#define LOOK_EVERY_MS 500

typedef enum { ROWS, CHOICE, TYPED, QUESTION, CODE } kind_t;

typedef struct {
    lv_obj_t *obj, *value, *knob;
    const setting_t *s;             // NULL: the Wi-Fi set-up's code
    const char *option;             // of a choice
} row_t;

static struct {
    lv_obj_t *panel, *back, *title, *note, *tabs, *tab[PAGES_MAX], *rows, *about, *field;
    const char *page[PAGES_MAX];
    int pages, page_at;
    kind_t kind;
    const setting_t *s;             // the one that is open
    row_t row[ROWS_MAX];
    int n, at;                      // how many rows, and the one the arrows are on
    int32_t scrolled;               // where the page's rows were when one was opened
    int left_at;                    // and which
    char options[OPTIONS_MAX];
    char value[TYPED_MAX + 1];      // what a question asks about
    kind_t asked_from;
    char typed[TYPED_MAX + 1];
    line_edit_t edit;
    bool set_up_shown, offered;     // the Wi-Fi set-up has its row; it opened by itself
} v;

static void (*shown_cb)(bool on);

static void open_page(void);
static void open_choice(void);
static void open_typed(void);
static void open_question(const char *value);
static void open_code(void);


static lv_obj_t *plain(lv_obj_t *parent) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, const lv_font_t *f, lv_color_t colour, const char *s) {
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, colour, 0);
    lv_label_set_text(l, s);
    return l;
}

static void set_text(lv_obj_t *label, const char *s) {
    if (strcmp(lv_label_get_text(label), s) != 0) {
        lv_label_set_text(label, s);
    }
}

static void value_of(const setting_t *s, char *out, size_t size) {
    out[0] = '\0';
    if (s->get != NULL) {
        s->get(out, size);
    }
}


// ---- Changes ----------------------------------------------------------------------------------------------------

// Why something was not taken, or "": on a page of rows beside its title, else in place of what the setting is about
static void complain(const char *why) {
    if (v.kind == ROWS) {
        set_text(v.note, why);
    } else if (v.about != NULL && why[0] != '\0') {
        lv_obj_set_style_text_color(v.about, C_YOU_TEXT, 0);
        char s[128];
        snprintf(s, sizeof s, "Not taken: %s", why);
        set_text(v.about, s);
    }
}


static void show_values(void) {
    char s[VALUE_MAX];
    if (v.kind == CHOICE) {
        value_of(v.s, s, sizeof s);
    }
    for (int i = 0; i < v.n; i++) {
        row_t *r = &v.row[i];
        bool on = false;
        if (v.kind == CHOICE) {
            on = r->option != NULL && strcmp(r->option, s) == 0;
        } else if (r->s != NULL && r->value != NULL) {
            value_of(r->s, s, sizeof s);
            set_text(r->value, s);
        } else if (r->knob != NULL) {
            value_of(r->s, s, sizeof s);
            const bool is_on = strcmp(s, "on") == 0;
            lv_obj_set_style_bg_color(lv_obj_get_parent(r->knob), is_on ? C_CURSOR : C_THINKING_EDGE, 0);
            lv_obj_set_x(r->knob, is_on ? SWITCH_W - KNOB - 4 : 4);
        }
        lv_obj_set_style_bg_color(r->obj, on ? C_CURSOR : C_ROW, 0);
        lv_obj_set_style_bg_opa(r->obj, on || i == v.at ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(r->obj, on || i != v.at ? 1 : 2, 0);
        lv_obj_set_style_border_side(r->obj, on && i == v.at ? LV_BORDER_SIDE_FULL : LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_color(r->obj, on && i == v.at ? C_HER_TEXT : C_ROW_EDGE, 0);
    }
}


// A change was made, or not (then `why`, to be freed). On the screen's task
static void show_result(void *arg) {
    char *why = *(char **) arg;
    if (!settings_view_shown()) {
        free(why);
        return;
    }
    if (why == NULL && v.kind == TYPED) {
        open_page();
    }
    complain(why != NULL ? why : "");
    show_values();
    free(why);
}

static void changed(bool ok, const char *err) {
    char *why = ok ? NULL : strdup(err[0] != '\0' ? err : "it could not be changed");
    if (!screen_run(show_result, &why, sizeof why)) {
        free(why);
    }
}


static void change(const char *value) {
    complain("");
    settings_change(v.s->key, value, changed);
}


// A careful one asks first; what was typed was asked for by its button already
static void want(const char *value) {
    if (v.s->careful) {
        open_question(value);
    } else {
        change(value);
    }
}


// ---- What a finger or Enter does --------------------------------------------------------------------------------

static void leave(void) {
    if (v.kind == ROWS || v.offered) {
        lv_obj_set_hidden(v.panel, true);
        v.offered = false;
        lv_obj_clean(v.rows);
        v.n = 0;
        planes_cover(PLANE_SETTINGS, NULL);
        planes_cover(PLANE_SETTINGS_SIDES, NULL);
        events_add("someone closed your settings");
        shown_cb(false);
    } else if (v.kind == QUESTION && v.asked_from == CHOICE) {
        open_choice();
    } else {
        open_page();
    }
}


static void close_all(lv_event_t *e) {
    (void) e;
    v.kind = ROWS;
    leave();
}

static void go_back(lv_event_t *e) {
    (void) e;
    leave();
}


static void use_row(int i) {
    const row_t *r = &v.row[i];
    v.at = i;
    if (v.kind == CHOICE) {
        char now[VALUE_MAX];
        value_of(v.s, now, sizeof now);
        if (strcmp(now, r->option) != 0) {
            want(r->option);
        }
        if (v.kind == CHOICE) {
            show_values();
        }
        return;
    }
    v.left_at = i;
    v.scrolled = lv_obj_get_scroll_y(v.rows);
    v.s = r->s;
    if (r->s == NULL) {
        open_code();
        return;
    }
    switch (r->s->kind) {
        case SETTING_SWITCH: {
            char now[VALUE_MAX];
            value_of(r->s, now, sizeof now);
            want(strcmp(now, "on") == 0 ? "off" : "on");
            break;
        }
        case SETTING_CHOICE: open_choice(); return;
        case SETTING_TEXT:
        case SETTING_NUMBER:
        case SETTING_SECRET: open_typed(); return;
        case SETTING_ACTION: want("1"); break;
        case SETTING_STATUS: break;
    }
    if (v.kind == ROWS) {
        show_values();
    }
}


static void tapped(lv_event_t *e) {
    use_row((int) (intptr_t) lv_event_get_user_data(e));
}


// The blue button: what was typed is kept, or the question is answered yes
static void go(void) {
    if (v.kind == QUESTION) {
        const kind_t from = v.asked_from;
        char value[sizeof v.value];
        strcpy(value, v.value);
        if (from == CHOICE) {
            open_choice();
        } else {
            open_page();
        }
        change(value);
    } else if (v.kind == TYPED && v.s->kind == SETTING_SECRET && v.typed[0] == '\0') {
        open_question("");                              // nothing typed clears it: not by a slip
    } else if (v.kind == TYPED) {
        change(v.typed);
    }
}

static void tapped_go(lv_event_t *e) {
    (void) e;
    go();
}


// ---- What is on the panel ---------------------------------------------------------------------------------------

// Everything under the head made anew, with the title and whether there is a way back
static void clear(kind_t kind, const char *title) {
    lv_obj_set_parent(v.field, v.panel);                // it stays, for the next typed setting
    lv_obj_set_hidden(v.field, true);
    lv_obj_clean(v.rows);
    v.about = NULL;
    v.n = 0;
    v.at = -1;
    v.kind = kind;
    const bool rows = kind == ROWS;
    lv_obj_set_hidden(v.back, rows);
    lv_obj_set_x(v.title, rows ? SIDE : SIDE + 36);
    set_text(v.title, title);
    set_text(v.note, "");
    lv_obj_set_hidden(v.tabs, !rows);
    const int32_t y = rows ? ROWS_Y : HEAD_H;
    lv_obj_set_y(v.rows, y);
    lv_obj_set_height(v.rows, H - y - 2);
    lv_obj_scroll_to_y(v.rows, 0, LV_ANIM_OFF);
}


static void add_about(const char *s, text_size_t size, lv_color_t colour) {
    v.about = text(v.rows, font(size), colour, s);
    lv_label_set_long_mode(v.about, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(v.about, ROWS_W);
    lv_obj_set_style_pad_hor(v.about, ROW_PAD, 0);
    lv_obj_set_style_pad_bottom(v.about, 14, 0);
}


static bool only_to_read(int i) {
    return v.kind == ROWS && v.row[i].s != NULL && v.row[i].s->kind == SETTING_STATUS;
}


static row_t *add_row(const char *label) {
    if (v.n == ROWS_MAX) {
        return NULL;
    }
    row_t *r = &v.row[v.n];
    *r = (row_t) {.obj = plain(v.rows)};
    lv_obj_set_size(r->obj, ROWS_W, ROW_H);
    lv_obj_set_style_radius(r->obj, ROW_RADIUS, 0);
    lv_obj_set_clickable(r->obj, true);
    lv_obj_add_event_cb(r->obj, tapped, LV_EVENT_CLICKED, (void *) (intptr_t) v.n);
    lv_obj_align(text(r->obj, font(TEXT_26), C_TEXT, label), LV_ALIGN_LEFT_MID, ROW_PAD, 0);
    v.n++;
    return r;
}


static void add_setting(const setting_t *s) {
    row_t *r = add_row(s->label);
    if (r == NULL) {
        return;
    }
    r->s = s;
    if (s->kind == SETTING_SWITCH) {
        lv_obj_t *track = plain(r->obj);
        lv_obj_set_size(track, SWITCH_W, SWITCH_H);
        lv_obj_align(track, LV_ALIGN_RIGHT_MID, -ROW_PAD, 0);
        lv_obj_set_style_radius(track, SWITCH_H / 2, 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
        lv_obj_set_clickable(track, false);
        r->knob = plain(track);
        lv_obj_set_size(r->knob, KNOB, KNOB);
        lv_obj_set_y(r->knob, (SWITCH_H - KNOB) / 2);
        lv_obj_set_style_radius(r->knob, KNOB / 2, 0);
        lv_obj_set_style_bg_color(r->knob, C_TEXT, 0);
        lv_obj_set_style_bg_opa(r->knob, LV_OPA_COVER, 0);
        lv_obj_set_clickable(r->knob, false);
        return;
    }
    if (s->get == NULL) {
        return;                                         // done here: nothing to show, nowhere to go
    }
    const bool leads_on = s->kind != SETTING_STATUS;
    if (leads_on) {
        lv_obj_align(text(r->obj, &lv_font_montserrat_28, C_NOTE, LV_SYMBOL_RIGHT), LV_ALIGN_RIGHT_MID, -ROW_PAD, 0);
    }
    r->value = text(r->obj, font(TEXT_26), C_HER_TEXT, "");
    lv_obj_update_layout(r->obj);
    const int32_t label_w = lv_obj_get_width(lv_obj_get_child(r->obj, 0)), end = ROW_PAD + (leads_on ? ARROW_W : 0);
    lv_label_set_long_mode(r->value, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(r->value, ROWS_W - ROW_PAD - label_w - VALUE_GAP - end, font(TEXT_26)->line_height);
    lv_obj_set_style_text_align(r->value, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(r->value, LV_ALIGN_RIGHT_MID, -end, 0);
}


static void add_buttons(const char *go_text) {
    lv_obj_t *both = plain(v.rows);
    lv_obj_set_size(both, ROWS_W, ROW_H + 2 * ROW_PAD);
    const int32_t w = (ROWS_W - 3 * ROW_PAD) / 2;
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = plain(both);
        lv_obj_set_pos(b, ROW_PAD + i * (w + ROW_PAD), ROW_PAD);
        lv_obj_set_size(b, w, ROW_H);
        lv_obj_set_style_radius(b, BUTTON_RADIUS, 0);
        lv_obj_set_style_bg_color(b, i == 0 ? C_ROW : C_CURSOR, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_70, LV_STATE_PRESSED);
        lv_obj_set_clickable(b, true);
        lv_obj_add_event_cb(b, i == 0 ? go_back : tapped_go, LV_EVENT_CLICKED, NULL);
        lv_obj_center(text(b, font(TEXT_26), C_TEXT, i == 0 ? "Cancel" : go_text));
    }
}


static void open_page(void) {
    const bool same = v.kind != ROWS || v.n > 0;
    clear(ROWS, "Settings");
    for (int i = 0; i < v.pages; i++) {
        const bool on = i == v.page_at;
        lv_obj_set_style_bg_opa(v.tab[i], on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(v.tab[i], on ? C_TEXT : C_THINKING, 0);
    }
    const char *name = v.page[v.page_at];
    v.set_up_shown = strcmp(name, "Wi-Fi") == 0 && wifi_setting_up();
    if (v.set_up_shown) {
        lv_obj_t *obj = add_row("Set-up QR code")->obj;
        lv_obj_align(text(obj, &lv_font_montserrat_28, C_NOTE, LV_SYMBOL_RIGHT), LV_ALIGN_RIGHT_MID, -ROW_PAD, 0);
    }
    size_t n;
    const setting_t *all = settings_all(&n);
    for (size_t i = 0; i < n; i++) {
        if (strcmp(all[i].page, name) == 0) {
            add_setting(&all[i]);
        }
    }
    lv_obj_update_layout(v.rows);
    v.at = same ? LV_CLAMP(0, v.left_at, v.n - 1) : 0;
    while (v.at + 1 < v.n && only_to_read(v.at)) {
        v.at++;
    }
    lv_obj_scroll_to_y(v.rows, same ? v.scrolled : 0, LV_ANIM_OFF);
    show_values();
}


static void go_to_page(int i) {
    if (i >= 0 && i < v.pages) {
        v.page_at = i;
        v.left_at = 0;
        v.scrolled = 0;
        open_page();
    }
}

static void tapped_tab(lv_event_t *e) {
    go_to_page((int) (intptr_t) lv_event_get_user_data(e));
}


static void open_choice(void) {
    clear(CHOICE, v.s->label);
    add_about(v.s->about, TEXT_22, C_THINKING);
    char now[VALUE_MAX];
    value_of(v.s, now, sizeof now);
    const int n = v.s->choices(v.options, sizeof v.options);
    const char *o = v.options;
    v.at = 0;
    for (int i = 0; i < n; i++, o += strlen(o) + 1) {
        row_t *r = add_row(o);
        if (r != NULL) {
            r->option = o;
            v.at = strcmp(o, now) == 0 ? i : v.at;
        }
    }
    show_values();
    if (v.n > 0) {
        lv_obj_update_layout(v.rows);
        lv_obj_scroll_to_view(v.row[v.at].obj, LV_ANIM_OFF);
    }
}


static void open_typed(void) {
    clear(TYPED, v.s->label);
    add_about(v.s->about, TEXT_22, C_THINKING);
    v.edit.secret = v.s->kind == SETTING_SECRET;
    v.typed[0] = '\0';
    if (!v.edit.secret) {
        value_of(v.s, v.typed, sizeof v.typed);
    }
    v.edit.at = strlen(v.typed);
    lv_obj_set_parent(v.field, v.rows);
    lv_obj_set_hidden(v.field, false);
    add_buttons("Save");
    line_edit_show(&v.edit, "");
}


// `value` is what the change is to; an action's says nothing
static void open_question(const char *value) {
    const setting_t *s = v.s;
    v.asked_from = v.kind;
    snprintf(v.value, sizeof v.value, "%s", value);
    char ask[200];
    const char *at = s->ask != NULL ? strstr(s->ask, "%s") : NULL;
    if (s->kind == SETTING_SECRET) {
        snprintf(ask, sizeof ask, "Clear it? She can't use an engine that asks for one.");
    } else if (at != NULL) {
        snprintf(ask, sizeof ask, "%.*s%s%s", (int) (at - s->ask), s->ask, value, at + 2);
    } else if (s->ask != NULL) {
        snprintf(ask, sizeof ask, "%s", s->ask);
    } else if (s->kind == SETTING_ACTION) {
        snprintf(ask, sizeof ask, "%s.", s->about);
    } else {
        snprintf(ask, sizeof ask, "Change to %s?", value);
    }
    clear(QUESTION, s->label);
    add_about(ask, TEXT_26, C_TEXT);
    add_buttons(s->kind == SETTING_ACTION ? s->label : s->kind == SETTING_SECRET ? "Clear" : "Change");
}


// The Wi-Fi set-up, as the unit's: its code for Espressif's app
static void open_code(void) {
    char s[200];
    clear(CODE, "Wi-Fi set-up");
    snprintf(s, sizeof s, "Scan it with the ESP SoftAP Prov app (Espressif). It joins %s and gives her your network.", wifi_setup_name());
    add_about(s, TEXT_22, C_THINKING);
    lv_obj_t *middle = plain(v.rows);
    lv_obj_set_size(middle, ROWS_W, CODE_SIZE + 2 * CODE_EDGE);
    lv_obj_t *code = lv_qrcode_create(middle);
    lv_qrcode_set_size(code, CODE_SIZE);
    lv_obj_set_style_border_width(code, CODE_EDGE, 0);
    lv_obj_set_style_border_color(code, lv_color_white(), 0);
    lv_obj_center(code);
    wifi_setup_code(s, sizeof s);
    lv_qrcode_update(code, s, strlen(s));
}


// ---- Keys, and what changes by itself ---------------------------------------------------------------------------

static void move(int by) {
    int to = v.at + by;
    while (to >= 0 && to < v.n && only_to_read(to)) {
        to += by;
    }
    if (to >= 0 && to < v.n) {
        v.at = to;
        show_values();
        lv_obj_scroll_to_view(v.row[to].obj, LV_ANIM_OFF);
    } else {
        lv_obj_scroll_to_y(v.rows, by < 0 ? 0 : LV_COORD_MAX, LV_ANIM_OFF);
    }
}


void settings_view_key(uint32_t key) {
    if (key == LV_KEY_ESC) {
        leave();
    } else if (v.kind == TYPED) {
        if (key == LV_KEY_ENTER) {
            go();
            return;
        }
        const bool letter = key > ' ' && key < 127 && (v.s->kind != SETTING_NUMBER || isdigit((int) key));
        if (letter ? line_edit_insert(&v.edit, (const char[2]) {(char) key, '\0'}) : line_edit_key(&v.edit, key)) {
            line_edit_show(&v.edit, "");
        }
    } else if (v.kind == QUESTION) {
        if (key == LV_KEY_ENTER) {
            go();
        }
    } else if (v.kind != CODE) {
        if (key == LV_KEY_UP || key == LV_KEY_DOWN) {
            move(key == LV_KEY_UP ? -1 : 1);
        } else if (key == LV_KEY_ENTER && v.at >= 0 && v.at < v.n) {
            use_row(v.at);
        } else if (v.kind == ROWS && (key == LV_KEY_LEFT || key == LV_KEY_RIGHT)) {
            go_to_page(v.page_at + (key == LV_KEY_LEFT ? -1 : 1));
        }
    }
}


static int page_named(const char *name) {
    for (int i = 0; i < v.pages; i++) {
        if (strcmp(v.page[i], name) == 0) {
            return i;
        }
    }
    return 0;
}


static void look(lv_timer_t *t) {
    (void) t;
    static bool was;
    const bool set_up = wifi_setting_up();
    if (set_up && !was && !settings_view_shown()) {     // without a network she can't answer: offered, once
        settings_view_open();
        v.page_at = page_named("Wi-Fi");
        open_code();
        v.offered = true;
    } else if (!set_up && was && settings_view_shown() && v.kind == CODE) {
        leave();                                        // it has its network
    }
    was = set_up;
    if (!settings_view_shown()) {
        return;
    }
    if (v.kind == ROWS && strcmp(v.page[v.page_at], "Wi-Fi") == 0 && set_up != v.set_up_shown) {
        open_page();
    } else if (v.kind == ROWS || v.kind == CHOICE) {
        show_values();
    }
}


// ---- Made -------------------------------------------------------------------------------------------------------

void settings_view_open(void) {
    if (settings_view_shown()) {
        return;
    }
    shown_cb(true);
    v.page_at = v.left_at = 0;
    v.scrolled = 0;
    v.kind = ROWS;
    lv_obj_set_hidden(v.panel, false);
    open_page();
    look_cover(PLANE_SETTINGS, PLANE_SETTINGS_SIDES, X, Y, W, H, RADIUS);
    events_add("someone opened your settings on the screen");
}


bool settings_view_shown(void) {
    return !lv_obj_is_hidden(v.panel);
}


lv_obj_t *settings_view_panel(void) {
    return v.panel;
}


static lv_obj_t *sign_button(const char *sign, int32_t x, int32_t w, lv_event_cb_t cb) {
    lv_obj_t *b = plain(v.panel);
    lv_obj_set_pos(b, x, 0);
    lv_obj_set_size(b, w, HEAD_H);
    lv_obj_set_clickable(b, true);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, NULL);
    lv_obj_center(text(b, &lv_font_montserrat_28, C_TEXT, sign));
    return b;
}


void settings_view_create(lv_obj_t *screen, void (*shown)(bool on)) {
    shown_cb = shown;
    v.panel = plain(screen);
    lv_obj_set_pos(v.panel, X, Y);
    lv_obj_set_size(v.panel, W, H);
    lv_obj_set_style_radius(v.panel, RADIUS, 0);
    lv_obj_set_style_bg_color(v.panel, C_BOX, 0);
    lv_obj_set_style_bg_opa(v.panel, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(v.panel, C_BOX_EDGE, 0);
    lv_obj_set_style_border_width(v.panel, 1, 0);
    lv_obj_set_clickable(v.panel, true);
    lv_obj_set_hidden(v.panel, true);
    v.title = text(v.panel, font(TEXT_30), C_TEXT, "");
    lv_obj_set_y(v.title, (HEAD_H - font(TEXT_30)->line_height) / 2);
    v.back = sign_button(LV_SYMBOL_LEFT, 0, SIDE + 36 + 200, go_back);
    lv_obj_align(lv_obj_get_child(v.back, 0), LV_ALIGN_LEFT_MID, SIDE, 0);
    sign_button(LV_SYMBOL_CLOSE, W - 88, 88, close_all);
    v.note = text(v.panel, font(TEXT_22), C_YOU_TEXT, "");
    lv_label_set_long_mode(v.note, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(v.note, W - 180 - 88, font(TEXT_22)->line_height);
    lv_obj_set_pos(v.note, 180, (HEAD_H - font(TEXT_22)->line_height) / 2 + 2);

    size_t n;
    const setting_t *all = settings_all(&n);
    v.tabs = plain(v.panel);
    lv_obj_set_pos(v.tabs, TABS_X, HEAD_H);
    lv_obj_set_size(v.tabs, W - 2 * TABS_X, TAB_H);
    lv_obj_set_flex_flow(v.tabs, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(v.tabs, TAB_GAP, 0);
    for (size_t i = 0; i < n && v.pages < PAGES_MAX; i++) {
        if (v.pages > 0 && strcmp(v.page[v.pages - 1], all[i].page) == 0) {
            continue;
        }
        lv_obj_t *tab = v.tab[v.pages] = plain(v.tabs);
        lv_obj_set_size(tab, LV_SIZE_CONTENT, TAB_H);
        lv_obj_set_style_pad_hor(tab, TAB_PAD, 0);
        lv_obj_set_style_radius(tab, ROW_RADIUS, 0);
        lv_obj_set_style_bg_color(tab, C_CURSOR, 0);
        lv_obj_set_style_text_font(tab, font(TEXT_26), 0);
        lv_obj_set_clickable(tab, true);
        lv_obj_add_event_cb(tab, tapped_tab, LV_EVENT_CLICKED, (void *) (intptr_t) v.pages);
        lv_obj_t *l = lv_label_create(tab);
        lv_label_set_text(l, all[i].page);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        v.page[v.pages++] = all[i].page;
    }

    v.rows = lv_obj_create(v.panel);
    lv_obj_remove_style_all(v.rows);
    lv_obj_set_x(v.rows, ROWS_X);
    lv_obj_set_width(v.rows, ROWS_W);
    lv_obj_set_flex_flow(v.rows, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(v.rows, LV_DIR_VER);

    v.field = plain(v.panel);
    lv_obj_set_size(v.field, ROWS_W - 2 * ROW_PAD, FIELD_H);
    lv_obj_set_style_margin_left(v.field, ROW_PAD, 0);
    lv_obj_set_style_margin_ver(v.field, 4, 0);
    lv_obj_set_style_radius(v.field, BUTTON_RADIUS, 0);
    lv_obj_set_style_bg_color(v.field, C_LINE, 0);
    lv_obj_set_style_bg_opa(v.field, LV_OPA_COVER, 0);
    lv_obj_set_hidden(v.field, true);
    line_edit_create(&v.edit, v.field, font(TEXT_26), C_LINE_TEXT, v.typed, TYPED_MAX);
    lv_obj_set_width(v.edit.view, ROWS_W - 2 * ROW_PAD - 2 * 16);
    lv_obj_align(v.edit.view, LV_ALIGN_LEFT_MID, 16, 0);
    lv_timer_create(look, LOOK_EVERY_MS, NULL);
}
