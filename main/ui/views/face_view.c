#include "face_view.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_cfg.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_random.h"
#include "face_pack.h"
#include "face_part.h"

#define TAG "FaceView"

#define TICK_MS 10
#define LOCK_MS 1000

// Where the face sits on the screen in each layout: the face's centre on the baked canvas and its scale on the panel.
// The same numbers as tools/face_bake/bake_board.py (LAYOUTS), which baked the pictures for them
typedef struct {
    const char *name;
    float cx, cy, s;
} layout_t;

static const layout_t LAYOUT_FACE = {"face", 450, 446, .94f};
static const layout_t LAYOUT_TALK = {"talk", 352, 452, .62f};
#define MOVE_MS 400

// The speech bubble, beside her face in the talk layout
#define BUBBLE_X 12
#define BUBBLE_Y 16
#define BUBBLE_W 176
#define BUBBLE_H 248
#define BUBBLE_TAIL 14

// Typing: characters a second, and how long the bubble stays after the last one
#define TYPE_CPS 17
#define LINGER_MS 1500
#define LINGER_PER_CHAR_MS 40
#define LINGER_MAX_MS 6000

// A touch: she looks at it and reacts; three taps in this time are a pat
#define REACT_MS 1600
#define PAT_WINDOW_MS 1500
#define TOUCHES_KEPT 16

typedef struct {
    const char *name;
    const char *eyeL, *eyeR, *mouth;
    bool gaze;                      // she looks around with this expression
} expression_t;

static const expression_t EXPRESSIONS[] = {
    {"neutral",   "open",    "open",    "smile", true},
    {"happy",     "happy",   "happy",   "a",     false},
    {"laugh",     "happy",   "happy",   "laugh", false},
    {"wink",      "open",    "happy",   "smile", false},
    {"shy",       "down",    "down",    "smile", false},
    {"surprised", "wide",    "wide",    "o",     false},
    {"thinking",  "up",      "up",      "pout",  false},
    {"sad",       "sad",     "sad",     "frown", false},
    {"pout",      "annoyed", "annoyed", "pout",  false},
    {"sleepy",    "half",    "half",    "smile", false},
};
#define EXPRESSION_COUNT (sizeof(EXPRESSIONS) / sizeof(EXPRESSIONS[0]))

static const char *const DEMO_LINES[] = {
    "Hi! I'm Xiaoman. This is my face on the turret's screen.",
    "Every part of me you see is a picture of me, swapped in pieces.",
    "Touch the screen and I'll look at you.",
};

typedef struct {
    int16_t x, y;
    uint32_t ms;
    bool pat;
} touch_t;

static struct {
    bool ready;
    lv_obj_t *screen, *base, *move, *bubble, *label;
    lv_timer_t *timer;
    face_part_t eyeL, eyeR, mouth;

    const expression_t *expr;       // as told
    const expression_t *shown;      // as told, or her reaction to a touch
    uint32_t react_until;

    const char *gaze;               // NULL: at you
    uint32_t gaze_until, next_glance, next_blink;
    bool gaze_held;                 // told where to look

    const layout_t *layout;
    bool moving;
    lv_anim_t move_anim;
    const layout_t *move_from, *move_to;

    char *text;
    size_t text_len, typed;
    bool typing;
    uint32_t next_char_ms, next_mouth_ms, bubble_until;
    bool bubble_shown;

    bool demo;
    uint32_t next_demo;
    unsigned demo_at;

    touch_t touches[TOUCHES_KEPT];
    unsigned touch_count;
    uint32_t taps[3];
} fv;


static uint32_t rand_between(uint32_t lo, uint32_t hi) {
    return lo + esp_random() % (hi - lo + 1);
}


static const expression_t *find_expression(const char *name) {
    for (size_t i = 0; i < EXPRESSION_COUNT; i++) {
        if (strcmp(EXPRESSIONS[i].name, name) == 0) {
            return &EXPRESSIONS[i];
        }
    }
    return NULL;
}


// ---- Rest states: the expression shown, and where she looks when it lets her --------------------------------

static void apply_rest(uint16_t fade_ms) {
    const expression_t *e = fv.shown;
    const bool gazing = e->gaze && fv.gaze != NULL;
    face_part_rest(&fv.eyeL, gazing ? fv.gaze : e->eyeL, fade_ms);
    face_part_rest(&fv.eyeR, gazing ? fv.gaze : e->eyeR, fade_ms);
    if (!fv.typing) {
        face_part_rest(&fv.mouth, e->mouth, fade_ms);
    } else {
        fv.mouth.rest = e->mouth;
    }
}


static void show_expression(const expression_t *e, uint16_t fade_ms) {
    fv.shown = e;
    face_part_set(&fv.eyeL, NULL, 0);   // stop a blink under way, so the new eyes are not overwritten by its end
    face_part_set(&fv.eyeR, NULL, 0);
    apply_rest(fade_ms);
}


// ---- The layouts: the face alone, or beside the bubble, and the move between them ---------------------------

// Show the talk layout's base picture as the panel would show `at`: the talk picture covers more of her than the face
// picture, so it can stand in for every layout in between, scaled about the screen's centre
static void place_move_image(float cx, float cy, float s) {
    const float k = s / LAYOUT_TALK.s;
    lv_image_set_scale(fv.move, (uint32_t) (k * LV_SCALE_NONE + .5f));
    lv_obj_set_pos(fv.move, (int32_t) ((LAYOUT_TALK.cx - cx) * s), (int32_t) ((LAYOUT_TALK.cy - cy) * s));
}


static void move_exec(void *var, int32_t v) {
    (void) var;
    const float t = v / 1024.f;
    const layout_t *a = fv.move_from, *b = fv.move_to;
    place_move_image(a->cx + (b->cx - a->cx) * t, a->cy + (b->cy - a->cy) * t, a->s + (b->s - a->s) * t);
}


static void set_layout(const layout_t *layout) {
    fv.layout = layout;
    const face_image_t *base = face_pack_base(layout->name);
    if (base != NULL) {
        lv_image_set_src(fv.base, &base->dsc);
    }
    lv_obj_set_hidden(fv.base, false);
    lv_obj_set_hidden(fv.move, true);
    face_part_set_layout(&fv.eyeL, layout->name);
    face_part_set_layout(&fv.eyeR, layout->name);
    face_part_set_layout(&fv.mouth, layout->name);
    face_part_hide(&fv.eyeL, false);
    face_part_hide(&fv.eyeR, false);
    face_part_hide(&fv.mouth, false);
}


static void start_typing(void) {
    lv_label_set_text(fv.label, "");
    lv_obj_set_hidden(fv.bubble, false);
    fv.bubble_shown = true;
    fv.typing = true;
    fv.next_char_ms = lv_tick_get();
}


static void move_done(lv_anim_t *a) {
    (void) a;
    fv.moving = false;
    set_layout(fv.move_to);
    if (fv.move_to == &LAYOUT_TALK && fv.text != NULL) {
        start_typing();
    }
}


static void start_move(const layout_t *to) {
    if (fv.layout == to && !fv.moving) {
        return;
    }
    fv.move_from = fv.layout;
    fv.move_to = to;
    fv.moving = true;
    face_part_hide(&fv.eyeL, true);
    face_part_hide(&fv.eyeR, true);
    face_part_hide(&fv.mouth, true);
    lv_obj_set_hidden(fv.base, true);
    lv_obj_set_hidden(fv.bubble, true);
    fv.bubble_shown = false;
    lv_obj_set_hidden(fv.move, false);
    move_exec(NULL, 0);

    lv_anim_init(&fv.move_anim);
    lv_anim_set_var(&fv.move_anim, &fv.move_anim);
    lv_anim_set_exec_cb(&fv.move_anim, move_exec);
    lv_anim_set_values(&fv.move_anim, 0, 1024);
    lv_anim_set_duration(&fv.move_anim, MOVE_MS);
    lv_anim_set_path_cb(&fv.move_anim, lv_anim_path_ease_in_out);
    lv_anim_set_completed_cb(&fv.move_anim, move_done);
    lv_anim_start(&fv.move_anim);
}


// ---- Speech ---------------------------------------------------------------------------------------------------

static size_t utf8_next(const char *s, size_t at, size_t len) {
    if (at >= len) {
        return len;
    }
    at++;
    while (at < len && ((unsigned char) s[at] & 0xC0) == 0x80) {
        at++;
    }
    return at;
}


static void say(const char *text) {
    free(fv.text);
    fv.text = strdup(text);
    fv.text_len = fv.text ? strlen(fv.text) : 0;
    fv.typed = 0;
    if (fv.text == NULL || fv.text_len == 0) {
        return;
    }
    if (fv.layout == &LAYOUT_TALK && !fv.moving) {
        start_typing();
    } else {
        start_move(&LAYOUT_TALK);
    }
}


static void speech_tick(uint32_t now) {
    if (fv.typing) {
        if ((int32_t) (now - fv.next_char_ms) >= 0) {
            fv.typed = utf8_next(fv.text, fv.typed, fv.text_len);
            char c = fv.text[fv.typed];
            fv.text[fv.typed] = '\0';
            lv_label_set_text(fv.label, fv.text);
            fv.text[fv.typed] = c;
            fv.next_char_ms = now + 1000 / TYPE_CPS;
        }
        if ((int32_t) (now - fv.next_mouth_ms) >= 0) {
            static const char *const SYLLABLES[] = {"a", "talk", "o", "talk", "a", "smile"};
            face_part_set(&fv.mouth, SYLLABLES[esp_random() % 6], 50);
            fv.next_mouth_ms = now + rand_between(90, 150);
        }
        if (fv.typed >= fv.text_len) {
            fv.typing = false;
            face_part_rest(&fv.mouth, fv.shown->mouth, 90);
            uint32_t linger = LINGER_MS + LINGER_PER_CHAR_MS * (uint32_t) fv.text_len;
            fv.bubble_until = now + (linger < LINGER_MAX_MS ? linger : LINGER_MAX_MS);
        }
    } else if (fv.bubble_shown && (int32_t) (now - fv.bubble_until) >= 0) {
        fv.bubble_shown = false;
        lv_obj_set_hidden(fv.bubble, true);
        free(fv.text);
        fv.text = NULL;
        start_move(&LAYOUT_FACE);
    }
}


// The bubble's tail, pointing at her
static void bubble_draw_cb(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_REFR_EXT_DRAW_SIZE) {
        lv_event_set_ext_draw_size(e, BUBBLE_TAIL + 2);
        return;
    }
    lv_obj_t *obj = lv_event_get_target(e);
    lv_area_t a;
    lv_obj_get_coords(obj, &a);
    lv_draw_triangle_dsc_t tri;
    lv_draw_triangle_dsc_init(&tri);
    tri.color = lv_color_white();
    tri.opa = LV_OPA_COVER;
    const int32_t ty = a.y1 + 70;
    tri.p[0] = (lv_point_precise_t) {a.x2 - 1, ty};
    tri.p[1] = (lv_point_precise_t) {a.x2 + BUBBLE_TAIL, ty + 10};
    tri.p[2] = (lv_point_precise_t) {a.x2 - 1, ty + 22};
    lv_draw_triangle(lv_event_get_layer(e), &tri);
}


// ---- Touch ----------------------------------------------------------------------------------------------------

static void eyes_centre(int32_t *x, int32_t *y) {
    const face_image_t *l = face_pack_part(fv.layout->name, "eyeL", "closed");
    const face_image_t *r = face_pack_part(fv.layout->name, "eyeR", "closed");
    if (l == NULL || r == NULL) {
        *x = FACE_SCREEN_W / 2;
        *y = FACE_SCREEN_H / 3;
        return;
    }
    *x = (l->x + l->dsc.header.w / 2 + r->x + r->dsc.header.w / 2) / 2;
    *y = (l->y + l->dsc.header.h / 2 + r->y + r->dsc.header.h / 2) / 2;
}


static const char *direction_to(int32_t x, int32_t y) {
    int32_t mx, my;
    eyes_centre(&mx, &my);
    const int32_t dx = x - mx, dy = y - my;
    if (abs(dx) > abs(dy) * 6 / 5) {
        return abs(dx) > 50 ? (dx < 0 ? "left" : "right") : NULL;
    }
    return abs(dy) > 40 ? (dy < 0 ? "up" : "down") : NULL;
}


static void record_touch(int32_t x, int32_t y, bool pat) {
    if (fv.touch_count == TOUCHES_KEPT) {
        memmove(&fv.touches[0], &fv.touches[1], sizeof(touch_t) * (TOUCHES_KEPT - 1));
        fv.touch_count--;
    }
    fv.touches[fv.touch_count++] = (touch_t) {.x = (int16_t) x, .y = (int16_t) y, .ms = lv_tick_get(), .pat = pat};
}


static void screen_event_cb(lv_event_t *e) {
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    const uint32_t now = lv_tick_get();

    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        fv.gaze = direction_to(p.x, p.y);
        fv.gaze_until = now + REACT_MS;
        fv.gaze_held = true;
        apply_rest(80);
        return;
    }

    // A tap: happy, or laughing now and then; three taps in a moment are a pat, and she is shy
    fv.taps[0] = fv.taps[1];
    fv.taps[1] = fv.taps[2];
    fv.taps[2] = now;
    const bool pat = fv.taps[0] != 0 && now - fv.taps[0] < PAT_WINDOW_MS;
    record_touch(p.x, p.y, pat);
    if (pat) {
        fv.taps[0] = fv.taps[1] = fv.taps[2] = 0;
    }
    show_expression(find_expression(pat ? "shy" : (esp_random() % 3 == 0 ? "laugh" : "happy")), 90);
    fv.react_until = now + REACT_MS;
}


// ---- Her own life: blinking, glancing, the demo ---------------------------------------------------------------

static void blink(void) {
    static const face_step_t BLINK[] = {
        {"half", 35, 15}, {"closed", 35, 50}, {"half", 35, 15},
    };
    static const face_step_t DOUBLE[] = {
        {"half", 35, 15}, {"closed", 35, 40}, {"half", 35, 30}, {"closed", 35, 40}, {"half", 35, 15},
    };
    const bool twice = esp_random() % 7 == 0;
    face_part_play(&fv.eyeL, twice ? DOUBLE : BLINK, twice ? 5 : 3);
    face_part_play(&fv.eyeR, twice ? DOUBLE : BLINK, twice ? 5 : 3);
}


static void demo_tick(uint32_t now) {
    if (!fv.demo || (int32_t) (now - fv.next_demo) < 0 || fv.typing || fv.bubble_shown || fv.moving) {
        return;
    }
    fv.demo_at++;
    if (fv.demo_at % 4 == 0) {
        say(DEMO_LINES[(fv.demo_at / 4) % (sizeof(DEMO_LINES) / sizeof(DEMO_LINES[0]))]);
    } else {
        fv.expr = &EXPRESSIONS[fv.demo_at % EXPRESSION_COUNT];
        show_expression(fv.expr, 120);
    }
    fv.next_demo = now + 3500;
}


static void tick_cb(lv_timer_t *t) {
    (void) t;
    const uint32_t now = lv_tick_get();
    if (!fv.ready) {
        return;
    }

    if (fv.react_until != 0 && (int32_t) (now - fv.react_until) >= 0) {
        fv.react_until = 0;
        show_expression(fv.expr, 150);
    }

    // Where she looks: told, at a touch, or around by herself now and then
    if (fv.gaze_held && (int32_t) (now - fv.gaze_until) >= 0) {
        fv.gaze_held = false;
        fv.gaze = NULL;
        fv.next_glance = now + rand_between(1500, 4000);
        apply_rest(120);
    } else if (!fv.gaze_held && (int32_t) (now - fv.next_glance) >= 0) {
        static const char *const AROUND[] = {NULL, NULL, "left", "right", "up", "down"};
        fv.gaze = fv.gaze == NULL ? AROUND[2 + esp_random() % 4] : NULL;
        fv.next_glance = now + (fv.gaze ? rand_between(700, 1800) : rand_between(2500, 7000));
        apply_rest(110);
    }

    // Blinking, unless her eyes are closed already
    if ((int32_t) (now - fv.next_blink) >= 0) {
        fv.next_blink = now + rand_between(2500, 6000);
        const char *rest = fv.eyeL.rest;
        if (!fv.moving && strcmp(rest, "happy") != 0 && strcmp(rest, "closed") != 0) {
            blink();
        }
    }

    face_part_tick(&fv.eyeL, now);
    face_part_tick(&fv.eyeR, now);
    face_part_tick(&fv.mouth, now);
    speech_tick(now);
    demo_tick(now);
}


// ---- Creating, and the calls from other tasks -----------------------------------------------------------------

static lv_obj_t *image(lv_obj_t *parent) {
    lv_obj_t *img = lv_image_create(parent);
    lv_obj_set_clickable(img, false);
    return img;
}


void face_view_create(lv_obj_t *screen) {
    memset(&fv, 0, sizeof(fv));
    fv.screen = screen;
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);

    if (face_pack_base(LAYOUT_FACE.name) == NULL || face_pack_base(LAYOUT_TALK.name) == NULL) {
        face_view_stop("No face in flash.\nUpload one to /face.");
        return;
    }

    fv.base = image(screen);
    fv.move = image(screen);
    lv_image_set_src(fv.move, &face_pack_base(LAYOUT_TALK.name)->dsc);
    lv_image_set_pivot(fv.move, FACE_SCREEN_W / 2, FACE_SCREEN_H / 2);
    lv_obj_set_hidden(fv.move, true);

    fv.expr = fv.shown = &EXPRESSIONS[0];
    fv.layout = &LAYOUT_FACE;
    face_part_create(&fv.eyeL, screen, "eyeL", "open");
    face_part_create(&fv.eyeR, screen, "eyeR", "open");
    face_part_create(&fv.mouth, screen, "mouth", "smile");
    set_layout(&LAYOUT_FACE);

    fv.bubble = lv_obj_create(screen);
    lv_obj_remove_style_all(fv.bubble);
    lv_obj_set_pos(fv.bubble, BUBBLE_X, BUBBLE_Y);
    lv_obj_set_size(fv.bubble, BUBBLE_W, BUBBLE_H);
    lv_obj_set_style_bg_color(fv.bubble, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(fv.bubble, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(fv.bubble, 18, 0);
    lv_obj_set_style_pad_all(fv.bubble, 14, 0);
    lv_obj_set_clickable(fv.bubble, false);
    lv_obj_set_scrollable(fv.bubble, false);
    lv_obj_add_event_cb(fv.bubble, bubble_draw_cb, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(fv.bubble, bubble_draw_cb, LV_EVENT_REFR_EXT_DRAW_SIZE, NULL);
    lv_obj_set_hidden(fv.bubble, true);
    fv.label = lv_label_create(fv.bubble);
    lv_obj_set_width(fv.label, lv_pct(100));
    lv_obj_set_style_text_font(fv.label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(fv.label, lv_color_hex(0x262030), 0);
    lv_label_set_text(fv.label, "");

    lv_obj_add_event_cb(screen, screen_event_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(screen, screen_event_cb, LV_EVENT_CLICKED, NULL);

    const uint32_t now = lv_tick_get();
    fv.next_blink = now + 1500;
    fv.next_glance = now + 3000;
    fv.ready = true;
    fv.timer = lv_timer_create(tick_cb, TICK_MS, NULL);
    ESP_LOGI(TAG, "Her face is up");
}


bool face_view_express(const char *name) {
    const expression_t *e = find_expression(name);
    if (e == NULL || !fv.ready || !lvgl_port_lock(LOCK_MS)) {
        return false;
    }
    fv.expr = e;
    fv.react_until = 0;
    show_expression(e, 120);
    lvgl_port_unlock();
    return true;
}


bool face_view_look(const char *direction, uint32_t hold_ms) {
    const char *gaze;
    if (strcmp(direction, "centre") == 0 || strcmp(direction, "center") == 0) {
        gaze = NULL;
    } else if (strcmp(direction, "left") == 0 || strcmp(direction, "right") == 0 ||
               strcmp(direction, "up") == 0 || strcmp(direction, "down") == 0) {
        gaze = direction[0] == 'l' ? "left" : direction[0] == 'r' ? "right" : direction[0] == 'u' ? "up" : "down";
    } else {
        return false;
    }
    if (!fv.ready || !lvgl_port_lock(LOCK_MS)) {
        return false;
    }
    fv.gaze = gaze;
    fv.gaze_held = true;
    fv.gaze_until = lv_tick_get() + hold_ms;
    apply_rest(110);
    lvgl_port_unlock();
    return true;
}


void face_view_say(const char *text) {
    if (!fv.ready || !lvgl_port_lock(LOCK_MS)) {
        return;
    }
    say(text);
    lvgl_port_unlock();
}


void face_view_demo(bool on) {
    if (!fv.ready || !lvgl_port_lock(LOCK_MS)) {
        return;
    }
    fv.demo = on;
    fv.next_demo = lv_tick_get();
    lvgl_port_unlock();
}


bool face_view_rotate(int degrees) {
    if ((degrees != 90 && degrees != 270) || !lvgl_port_lock(LOCK_MS)) {
        return false;
    }
    lv_display_set_rotation(lv_display_get_default(),
                            degrees == 90 ? LV_DISPLAY_ROTATION_90 : LV_DISPLAY_ROTATION_270);
    lvgl_port_unlock();
    return true;
}


void face_view_stop(const char *message) {
    if (fv.screen == NULL || !lvgl_port_lock(LOCK_MS)) {
        return;
    }
    fv.ready = false;
    if (fv.timer != NULL) {
        lv_timer_delete(fv.timer);
        fv.timer = NULL;
    }
    lv_anim_delete(&fv.eyeL, NULL);
    lv_anim_delete(&fv.eyeR, NULL);
    lv_anim_delete(&fv.mouth, NULL);
    lv_anim_delete(&fv.move_anim, NULL);
    lv_obj_clean(fv.screen);
    lv_obj_t *label = lv_label_create(fv.screen);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, message);
    lv_obj_center(label);
    lvgl_port_unlock();
}


size_t face_view_take_touches(char *buf, size_t size) {
    size_t n = snprintf(buf, size, "[");
    if (lvgl_port_lock(LOCK_MS)) {
        for (unsigned i = 0; i < fv.touch_count && n < size; i++) {
            const touch_t *t = &fv.touches[i];
            n += snprintf(buf + n, size - n, "%s{\"x\":%d,\"y\":%d,\"ms\":%lu,\"kind\":\"%s\"}", i ? "," : "",
                          t->x, t->y, (unsigned long) t->ms, t->pat ? "pat" : "tap");
        }
        fv.touch_count = 0;
        lvgl_port_unlock();
    }
    if (n < size) {
        n += snprintf(buf + n, size - n, "]");
    }
    return n < size ? n : size - 1;
}


size_t face_view_status(char *buf, size_t size) {
    if (!fv.ready) {
        return snprintf(buf, size, "{\"face\":false}");
    }
    size_t n = 0;
    if (lvgl_port_lock(LOCK_MS)) {
        n = snprintf(buf, size,
                     "{\"face\":true,\"expression\":\"%s\",\"shown\":\"%s\",\"gaze\":\"%s\",\"layout\":\"%s\","
                     "\"moving\":%s,\"talking\":%s,\"bubble\":%s,\"demo\":%s}",
                     fv.expr->name, fv.shown->name, fv.gaze ? fv.gaze : "centre", fv.layout->name,
                     fv.moving ? "true" : "false", fv.typing ? "true" : "false", fv.bubble_shown ? "true" : "false",
                     fv.demo ? "true" : "false");
        lvgl_port_unlock();
    }
    return n < size ? n : size - 1;
}
