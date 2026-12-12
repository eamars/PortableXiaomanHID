#include "settings_view.h"

#include <stdio.h>
#include <string.h>

#include "app_cfg.h"
#include "esp_heap_caps.h"
#include "settings.h"
#include "settings_ui.h"
#include "ui_theme.h"
#include "wifi.h"

#define CHOICES_MAX 24
#define VALUE_MAX 160

static lv_obj_t *root;

#define PAGES_MAX 8
static settings_page_t *pages[PAGES_MAX];
static const char *page_names[PAGES_MAX];
static int page_count;

// A choice's options, taken when the page is built; the value it has when that is not one of them comes first
typedef struct {
    const setting_t *s;
    const char *options[CHOICES_MAX];
    int count;
    char text[640];
} choice_t;

static void value_of(const setting_t *s, char *out, size_t size) {
    out[0] = '\0';
    if (s->get) {
        s->get(out, size);
    }
}

static bool toggle_get(void *ctx) {
    char v[8];
    value_of(ctx, v, sizeof v);
    return !strcmp(v, "on");
}

static void toggle_set(bool on, void *ctx) {
    char err[80];
    settings_set(((const setting_t *) ctx)->key, on ? "on" : "off", err, sizeof err);
}

static int choice_get(void *ctx) {
    choice_t *c = ctx;
    char v[VALUE_MAX];
    value_of(c->s, v, sizeof v);
    for (int i = 0; i < c->count; i++) {
        if (!strcmp(c->options[i], v)) {
            return i;
        }
    }
    return 0;
}

static void choice_set(int index, void *ctx) {
    choice_t *c = ctx;
    char err[80];
    if (index >= 0 && index < c->count) {
        settings_set(c->s->key, c->options[index], err, sizeof err);
    }
}

// Each choice's options, one store a setting, filled again each time the rows are built
static choice_t *choice_for(const setting_t *s, size_t index) {
    static choice_t *stores[48];
    if (index >= sizeof stores / sizeof stores[0]) {
        return NULL;
    }
    if (stores[index] == NULL) {
        stores[index] = heap_caps_malloc(sizeof(choice_t), HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    }
    choice_t *c = stores[index];
    if (c == NULL) {
        return NULL;
    }
    memset(c, 0, sizeof *c);
    c->s = s;
    char value[VALUE_MAX];
    value_of(s, value, sizeof value);
    const int n = s->choices(c->text, sizeof c->text - sizeof value - 1);
    bool listed = false;
    const char *o = c->text;
    for (int i = 0; i < n && i < CHOICES_MAX - 1; i++, o += strlen(o) + 1) {
        listed = listed || !strcmp(o, value);
    }
    char *end = (char *) o + 1;   // after the list's closing ""
    if (!listed && value[0]) {
        strcpy(end, value);
        c->options[c->count++] = end;
    }
    o = c->text;
    for (int i = 0; i < n && c->count < CHOICES_MAX; i++, o += strlen(o) + 1) {
        c->options[c->count++] = o;
    }
    return c;
}

// A status row and a typed setting: its label, then its value
static void status_text(char *buf, size_t size, void *ctx) {
    const setting_t *s = ctx;
    char v[VALUE_MAX];
    value_of(s, v, sizeof v);
    snprintf(buf, size, "%s\n%s", s->label, v[0] ? v : "not set");
}

static void typed_here(char *buf, size_t size, void *ctx) {
    (void) ctx;
    snprintf(buf, size, "Typed settings: in a browser at\n%s.local/settings", wifi_name());
}

static void action_run(void *ctx) {
    char err[80];
    settings_set(((const setting_t *) ctx)->key, "1", err, sizeof err);
}

// A row's question, one store a setting, kept while its row is (the rows are built again each time they open)
static const char *question(const char *format, const char *label, size_t index) {
    static char *stores[48];
    if (index >= sizeof stores / sizeof stores[0]) {
        return NULL;
    }
    if (stores[index] == NULL) {
        stores[index] = heap_caps_malloc(96, HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    }
    if (stores[index] != NULL) {
        snprintf(stores[index], 96, format, label);
    }
    return stores[index];
}

static void add_row(settings_page_t *page, const setting_t *s, size_t index) {
    switch (s->kind) {
        case SETTING_SWITCH:
            settings_row_toggle(page, s->label, toggle_get, toggle_set, (void *) s);
            break;
        case SETTING_CHOICE: {
            choice_t *c = choice_for(s, index);
            if (c != NULL && c->count > 0) {
                settings_row_choice(page, s->label, c->options, c->count, choice_get, choice_set, c);
                if (s->careful) {
                    settings_row_asks(page, question("%s: %%s?", s->label, index), "Change");
                }
            }
            break;
        }
        case SETTING_ACTION:
            if (!strcmp(s->key, "unit.reset")) {
                settings_row_reset(page, s->label, "Reset the settings? Her agent goes on and the screen turns "
                                   "with gravity; her engine and character stay.", action_run, (void *) s);
            } else {
                settings_row_action(page, NULL, s->label, NULL, (void *) s, action_run,
                                    s->careful ? question("%s?", s->label, index) : NULL, s->label, false);
            }
            break;
        default:   // read here; typed in a browser
            settings_row_status(page, status_text, (void *) s);
            break;
    }
}

static void close_cb(void) {
    settings_view_show(false);
}

static settings_page_t *page_of(const char *name) {
    for (int i = 0; i < page_count; i++) {
        if (!strcmp(page_names[i], name)) {
            return pages[i];
        }
    }
    return NULL;
}

// The pages' rows from the table, with the choices and values as they are now (her character files, say, are on her
// storage, mounted after the pages are made)
static void build_rows(void) {
    for (int i = 0; i < page_count; i++) {
        settings_page_clear(pages[i]);
    }
    size_t n;
    const setting_t *all = settings_all(&n);
    for (size_t i = 0; i < n; i++) {
        settings_page_t *page = page_of(all[i].page);
        if (page != NULL) {
            add_row(page, &all[i], i);
        }
    }
    settings_page_t *her = page_of("Her");
    if (her != NULL) {
        settings_row_status(her, typed_here, NULL);
    }
    for (int i = 0; i < page_count; i++) {
        settings_page_relayout(pages[i]);
    }
}

void settings_view_create(lv_obj_t *screen) {
    root = lv_obj_create(screen);
    lv_obj_remove_style_all(root);
    lv_obj_set_size(root, lv_pct(100), lv_pct(100));
    lv_obj_set_clickable(root, true);   // nothing under it takes a touch
    settings_page_t *hub = settings_ui_create(root, close_cb);
    size_t n;
    const setting_t *all = settings_all(&n);
    for (size_t i = 0; i < n && page_count < PAGES_MAX; i++) {
        if (page_of(all[i].page) == NULL) {
            page_names[page_count] = all[i].page;
            pages[page_count] = settings_page_create(all[i].page);
            settings_row_link(hub, NULL, all[i].page, NULL, NULL, pages[page_count]);
            page_count++;
        }
    }
    build_rows();
    settings_ui_start();
    lv_obj_set_hidden(root, true);
}

void settings_view_show(bool show) {
    if (root == NULL) {
        return;
    }
    if (show) {
        settings_ui_home();
        build_rows();
        lv_obj_move_foreground(root);
    }
    lv_obj_set_hidden(root, !show);
}
