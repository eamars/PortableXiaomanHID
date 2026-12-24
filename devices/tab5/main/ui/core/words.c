#include "words.h"

#include <string.h>

#include "esp_heap_caps.h"

#define EDGE 3                      // a letter may reach this far out of its own place

typedef struct {
    const lv_font_t *font;
    lv_color_t colour;
    int32_t w;
    int rows, under;
    const char *text;
    size_t n, shown;
    uint32_t *start;                // where each line begins; the last is laid out again as the text grows
    int lines, room;
    int top;                        // the first line in view
} words_t;


static uint32_t letter(const char *s, size_t n, size_t *at) {
    const unsigned char c = (unsigned char) s[*at];
    const int more = c < 0xC0 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
    uint32_t v = more == 0 ? c : c & (0x3F >> more);
    (*at)++;
    for (int i = 0; i < more && *at < n; i++) {
        v = v << 6 | ((unsigned char) s[(*at)++] & 0x3F);
    }
    return v;
}

static bool among(uint32_t c, const char *marks) {
    const size_t n = strlen(marks);
    for (size_t at = 0; at < n;) {
        if (letter(marks, n, &at) == c) {
            return true;
        }
    }
    return false;
}

static bool cjk(uint32_t c) {
    return c >= 0x2E80;
}

// Whether a line may end between a and b
static bool may_break(uint32_t a, uint32_t b) {
    if (b == ' ' || among(b, "。，、！？；：”’）》】〉」』…—～·%") || among(a, "“‘（《【〈「『")) {
        return false;
    }
    return a == ' ' || cjk(a) || cjk(b) || a == '-';
}


// What a letter looks like and how wide it is; the same for laying out and for drawing. False: nothing is drawn. Signs the
// font has not are left out when they are pictures (emoji) or marks of no width, else a box stands for them
static bool look_up(const lv_font_t *font, uint32_t c, lv_font_glyph_dsc_t *g) {
    if (c == '\t') {
        c = ' ';
    }
    if (c >= ' ' && lv_font_get_glyph_dsc(font, g, c, 0)) {
        return true;
    }
    const bool nothing = c < ' ' || (c >= 0x200B && c <= 0x200F) || (c >= 0x2600 && c <= 0x27BF) || (c >= 0xFE00 && c <= 0xFE0F) ||
                         c == 0xFEFF || c >= 0x1F000;
    *g = (lv_font_glyph_dsc_t) {.adv_w = (uint16_t) (nothing ? 0 : font->line_height * 2 / 3)};
    return false;
}

static int32_t letter_width(const lv_font_t *font, uint32_t c) {
    lv_font_glyph_dsc_t g;
    look_up(font, c, &g);
    return g.adv_w;
}


int32_t words_width(const lv_font_t *font, const char *text, size_t n) {
    int32_t x = 0;
    for (size_t at = 0; at < n;) {
        x += letter_width(font, letter(text, n, &at));
    }
    return x;
}

size_t words_fit(const lv_font_t *font, const char *text, size_t n, int32_t width, int32_t *used) {
    size_t fits = 0;
    *used = 0;
    for (size_t at = 0; at < n; fits = at) {
        const int32_t w = letter_width(font, letter(text, n, &at));
        if (*used + w > width) {
            break;
        }
        *used += w;
    }
    return fits;
}

static int32_t width(const words_t *w, size_t from, size_t to) {
    return words_width(w->font, w->text + from, to - from);
}


static bool begin_line(words_t *w, size_t at) {
    if (w->lines == w->room) {
        uint32_t *more = heap_caps_realloc(w->start, (size_t) (w->room + 32) * sizeof *more, MALLOC_CAP_SPIRAM);
        if (more == NULL) {
            return false;
        }
        w->start = more;
        w->room += 32;
    }
    w->start[w->lines++] = (uint32_t) at;
    return true;
}


// The lines from the last one on
static void lay_out(words_t *w) {
    if (w->lines == 0 && !begin_line(w, 0)) {
        return;
    }
    size_t at = w->start[w->lines - 1], break_at = 0;
    int32_t x = 0;
    uint32_t before = 0;
    while (at < w->n) {
        const size_t here = at;
        const uint32_t c = letter(w->text, w->n, &at);
        if (c == '\n') {
            if (w->rows > 0 && here == w->start[w->lines - 1]) {
                w->start[w->lines - 1] = (uint32_t) at;                 // a blank line: the next takes its place
            } else if (!begin_line(w, at)) {
                return;
            }
            x = 0;
            before = 0;
            break_at = 0;
            continue;
        }
        if (before != 0 && may_break(before, c)) {
            break_at = here;
        }
        const int32_t cw = letter_width(w->font, c);
        if (x + cw > w->w && c != ' ' && here > w->start[w->lines - 1]) {
            at = break_at > w->start[w->lines - 1] ? break_at : here;
            if (!begin_line(w, at)) {
                return;
            }
            x = 0;
            before = 0;
            break_at = 0;
            continue;
        }
        x += cw;
        before = c;
    }
}


static int line_of(const words_t *w, size_t at) {
    int i = w->lines - 1;
    while (i > 0 && w->start[i] > at) {
        i--;
    }
    return i;
}

static size_t line_end(const words_t *w, int line) {
    size_t end = line + 1 < w->lines ? w->start[line + 1] : w->n;
    end = LV_MIN(end, w->shown);
    while (end > w->start[line] && w->text[end - 1] == '\n') {
        end--;
    }
    return end;
}

static int last_line(const words_t *w) {
    return w->shown > 0 ? line_of(w, w->shown - 1) : 0;
}


// ---- Lines as pictures -------------------------------------------------------------------------------------------

// Finding and drawing each letter is what costs: a line's letters are drawn once, into a mask that is kept while the line
// is about, and a line that grows gets only its new letters. What the screen then draws is that mask
#define STRIPS 48                   // more than the lines a screen holds
#define GLYPH_MAX 64

typedef struct {
    const words_t *of;
    uint32_t start, end;            // the text in it, in bytes
    int32_t x;                      // where the next letter goes
    uint32_t used;
    size_t room;
    uint8_t *px;
    lv_image_dsc_t img;
} strip_t;

static strip_t strips[STRIPS];
static uint32_t uses;

static void drop_strips(const words_t *w) {
    for (int i = 0; i < STRIPS; i++) {
        if (strips[i].of == w) {
            strips[i].of = NULL;
            strips[i].used = 0;
        }
    }
}


// An empty box, for a letter the font has not
static void box_sign(strip_t *s, int32_t w, int32_t h) {
    const int32_t stride = (int32_t) s->img.header.stride, x1 = s->x + 2, x2 = s->x + w - 3, y1 = h / 5, y2 = h * 4 / 5;
    for (int32_t y = y1; y <= y2; y++) {
        for (int32_t x = x1; x <= x2 && x < stride; x++) {
            if (y <= y1 + 1 || y >= y2 - 1 || x <= x1 + 1 || x >= x2 - 1) {
                s->px[y * stride + x] = 0xFF;
            }
        }
    }
}

static void put_letters(strip_t *s, const words_t *w, size_t to) {
    static lv_draw_buf_t *glyph;
    if (glyph == NULL && (glyph = lv_draw_buf_create(GLYPH_MAX, GLYPH_MAX, LV_COLOR_FORMAT_A8, LV_STRIDE_AUTO)) == NULL) {
        return;
    }
    const int32_t stride = (int32_t) s->img.header.stride, h = (int32_t) s->img.header.h;
    for (size_t at = s->end; at < to;) {
        lv_font_glyph_dsc_t g;
        if (!look_up(w->font, letter(w->text, w->n, &at), &g)) {
            if (g.adv_w > 0) {
                box_sign(s, g.adv_w, w->font->line_height);
            }
            s->x += g.adv_w;
            continue;
        }
        const lv_draw_buf_t *b = g.box_w > 0 && g.box_w <= GLYPH_MAX && g.box_h <= GLYPH_MAX ? lv_font_get_glyph_bitmap(&g, glyph) : NULL;
        if (b != NULL) {
            const int32_t gs = (int32_t) lv_draw_buf_width_to_stride(g.box_w, LV_COLOR_FORMAT_A8);
            const int32_t x = s->x + g.ofs_x, y = w->font->line_height - w->font->base_line - g.box_h - g.ofs_y;
            for (int32_t r = LV_MAX(0, -y); r < g.box_h && y + r < h; r++) {
                uint8_t *to_px = s->px + (y + r) * stride + x;
                const uint8_t *from = b->data + r * gs;
                for (int32_t k = LV_MAX(0, -x); k < g.box_w && x + k < stride; k++) {
                    to_px[k] = LV_MAX(to_px[k], from[k]);
                }
            }
        }
        lv_font_glyph_release_draw_data(&g);
        s->x += g.adv_w;
    }
    s->end = (uint32_t) to;
}


static const lv_image_dsc_t *line_picture(const words_t *w, int line, size_t end) {
    strip_t *s = NULL, *oldest = &strips[0];
    for (int i = 0; i < STRIPS && s == NULL; i++) {
        if (strips[i].of == w && strips[i].start == w->start[line]) {
            s = &strips[i];
        } else if (strips[i].used < oldest->used) {
            oldest = &strips[i];
        }
    }
    if (s == NULL || s->end > end) {                    // not there; or it has letters that went to the next line
        s = s != NULL ? s : oldest;
        const uint32_t stride = (uint32_t) (w->w + 2 * EDGE + 3) & ~3u, h = (uint32_t) w->font->line_height;
        const size_t need = stride * h;
        s->of = NULL;
        if (s->room < need) {
            heap_caps_free(s->px);
            s->px = heap_caps_malloc(need, MALLOC_CAP_SPIRAM);
            s->room = s->px != NULL ? need : 0;
            if (s->px == NULL) {
                return NULL;
            }
        }
        memset(s->px, 0, need);
        s->img = (lv_image_dsc_t) {
            .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .w = stride, .h = h, .stride = stride},
            .data_size = (uint32_t) need, .data = s->px,
        };
        s->of = w;
        s->start = s->end = w->start[line];
        s->x = EDGE;
    }
    s->used = ++uses;
    put_letters(s, w, end);
    return &s->img;
}


static void draw(lv_event_t *e) {
    lv_obj_t *obj = lv_event_get_target_obj(e);
    const words_t *w = lv_obj_get_user_data(obj);
    if (w->text == NULL || w->lines == 0) {
        return;
    }
    lv_layer_t *layer = lv_event_get_layer(e);
    const lv_area_t clip = layer->_clip_area;
    lv_area_t at;
    lv_obj_get_content_coords(obj, &at);
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.recolor = w->colour;
    d.recolor_opa = LV_OPA_COVER;
    const int32_t h = w->font->line_height;
    const int last = LV_MIN(last_line(w), w->top + (clip.y2 - at.y1) / h);
    for (int i = LV_MAX(w->top, w->top + (clip.y1 - at.y1) / h); i <= last; i++) {
        const size_t end = line_end(w, i);
        const lv_image_dsc_t *line = end > w->start[i] ? line_picture(w, i, end) : NULL;
        if (line != NULL) {
            const int32_t y = at.y1 + (i - w->top) * h;
            const lv_area_t a = {at.x1 - EDGE, y, at.x1 - EDGE + line->header.w - 1, y + h - 1};
            d.src = line;
            lv_draw_image(layer, &d, &a);
        }
    }
}


static void gone(lv_event_t *e) {
    words_t *w = lv_obj_get_user_data(lv_event_get_target_obj(e));
    drop_strips(w);
    heap_caps_free(w->start);
    lv_free(w);
}


lv_obj_t *words_create(lv_obj_t *parent, const lv_font_t *font, lv_color_t colour, int32_t width, int rows) {
    words_t *w = lv_zalloc(sizeof *w);
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
    *w = (words_t) {.font = font, .colour = colour, .w = width, .rows = rows};
    lv_obj_set_user_data(obj, w);
    lv_obj_set_size(obj, width + EDGE, LV_MAX(rows, 1) * font->line_height);
    lv_obj_add_event_cb(obj, draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(obj, gone, LV_EVENT_DELETE, NULL);
    return obj;
}


void words_show(lv_obj_t *obj, const char *text, size_t n, size_t shown, bool fresh, int rows_under) {
    words_t *w = lv_obj_get_user_data(obj);
    const size_t before = w->shown;
    const bool grown = !fresh && n >= w->n && shown >= before;
    const int32_t begun = w->lines > 0 ? (int32_t) w->start[w->lines - 1] : 0;
    w->text = text;
    if (!grown) {
        w->lines = 0;
        drop_strips(w);
    }
    if (!grown || n != w->n) {
        w->n = n;
        lay_out(w);
    }
    // A word that was cut by the end of what there was may have gone to the next line
    const bool moved = grown && w->lines > 0 && before > 0 && (int32_t) w->start[line_of(w, before - 1)] > begun;
    w->shown = shown;
    w->under = rows_under;
    const int last = last_line(w), top = w->rows == 0 ? 0 : LV_MAX(0, last + 1 + rows_under - w->rows);
    if (w->rows == 0) {
        lv_obj_set_height(obj, (last + 1 + rows_under) * w->font->line_height);
    }
    if (!grown || moved || top != w->top) {
        w->top = top;
        lv_obj_invalidate(obj);
        return;
    }
    if (shown == before) {
        return;
    }
    lv_area_t at;
    lv_obj_get_content_coords(obj, &at);
    const int32_t h = w->font->line_height;
    for (int i = before > 0 ? line_of(w, before - 1) : 0; i <= last; i++) {
        const size_t from = LV_MAX(before, w->start[i]), to = line_end(w, i);
        if (to > from) {
            const int32_t x = at.x1 + width(w, w->start[i], from);
            const lv_area_t a = {x - EDGE, at.y1 + (i - top) * h, x + width(w, from, to) + EDGE, at.y1 + (i - top + 1) * h - 1};
            lv_obj_invalidate_area(obj, &a);
        }
    }
}


int32_t words_bottom(lv_obj_t *obj) {
    const words_t *w = lv_obj_get_user_data(obj);
    return (last_line(w) - w->top + 1) * w->font->line_height;
}
