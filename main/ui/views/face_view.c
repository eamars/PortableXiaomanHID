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
#include "nvs.h"

#define TAG "FaceView"

#define TICK_MS 10
#define GAZE_STEP_MS 30             // each step of her eyes on the way to where she looks
#define LOCK_MS 1000

// Where the face sits on the screen in each layout: the face's centre on the baked canvas and its scale on the panel.
// The same numbers as tools/face_bake/bake_board.py (LAYOUTS), which baked the pictures for them
typedef struct {
    const char *name;
    float cx, cy, s;
} layout_t;

static const layout_t LAYOUT_FACE = {"face", 450, 446, .94f};
static const layout_t LAYOUT_TALK = {"talk", 352, 452, .62f};
static const layout_t LAYOUT_PORTRAIT = {"portrait", 450, 525, .58f};
#define MOVE_MS 400

// Each orientation: her layout alone and while she talks (in landscape the face moves aside for the bubble; in portrait
// the bubble fits below her face, so nothing moves), and the bubble, its tail pointing at her
typedef struct {
    const layout_t *face, *talk;
    int16_t w, h;
    int16_t bubble_x, bubble_y, bubble_w, bubble_h;
    bool tail_up;                   // the tail on the bubble's top edge (portrait), or on its right edge (landscape)
} orientation_t;

static const orientation_t LANDSCAPE = {&LAYOUT_FACE, &LAYOUT_TALK, 456, 280, 12, 16, 176, 248, false};
static const orientation_t PORTRAIT = {&LAYOUT_PORTRAIT, &LAYOUT_PORTRAIT, 280, 456, 14, 300, 252, 142, true};
#define BUBBLE_TAIL 14
#define BUBBLE_PAD 14

#define NVS_NAMESPACE "face"
#define NVS_ROTATION "rotation"

LV_FONT_DECLARE(font_bubble_20)   // Noto Sans SC, ASCII and GB2312 (tools/fonts/make_bubble_font.py)

// Typing: characters a second (Chinese is read slower), and how long the bubble stays after the last one
#define TYPE_CPS 17
#define TYPE_CPS_CJK 7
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
    const orientation_t *orient;
    lv_obj_t *screen, *base, *move, *bubble, *text_box, *label;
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

// Where she looks: "open" (at you), or a direction with the baked steps on the way (bake.py, GAZE_STEPS = 3)
static const char *const GAZE_STATES[4][3] = {
    {"left1", "left2", "left"}, {"right1", "right2", "right"}, {"up1", "up2", "up"}, {"down1", "down2", "down"},
};

// How far a state looks (0 at you, 3 all the way) and which way; -1 for a state that is not a gaze
static int gaze_of(const char *state, int *dir) {
    *dir = -1;
    if (strcmp(state, "open") == 0) {
        return 0;
    }
    for (int d = 0; d < 4; d++) {
        for (int i = 0; i < 3; i++) {
            if (strcmp(state, GAZE_STATES[d][i]) == 0) {
                *dir = d;
                return i + 1;
            }
        }
    }
    return -1;
}


// The eye states between two gazes, in cuts: back to the centre along the old direction, then out along the new.
// The last state (`to` itself) is not in the path: it is the rest the part returns to
static uint8_t gaze_path(const char *from, const char *to, face_step_t *steps, uint8_t max) {
    int fd, td;
    int f = gaze_of(from, &fd), t = gaze_of(to, &td);
    uint8_t n = 0;
    if (f < 0 || t < 0) {
        return 0;
    }
    if (f > 0 && fd != td) {
        for (int i = f - 1; i >= 1 && n < max; i--) {
            steps[n++] = (face_step_t) {GAZE_STATES[fd][i - 1], 0, GAZE_STEP_MS};
        }
        if (t > 0 && n < max) {
            steps[n++] = (face_step_t) {"open", 0, GAZE_STEP_MS};
        }
        f = 0;
    }
    // Now f and t lie on one line through the centre (t's direction): the steps strictly between them
    const int d = t > 0 ? td : fd, step = t > f ? 1 : -1;
    for (int i = f + step; f != t && i != t && n < max; i += step) {
        steps[n++] = (face_step_t) {i == 0 ? "open" : GAZE_STATES[d][i - 1], 0, GAZE_STEP_MS};
    }
    return n;
}


// Where an eye rests: between gazes she moves her eyes step by step. Every change of her eyes and mouth is a cut, as
// in drawn animation: a cross-fade between two drawings shows both at once (two sets of lids, two mouths)
static void eye_rest(face_part_t *eye, const char *rest) {
    int d;
    if (gaze_of(eye->state, &d) < 0 || gaze_of(rest, &d) < 0 || face_part_playing(eye)) {
        face_part_rest(eye, rest, 0);
        return;
    }
    face_step_t steps[FACE_PART_STEPS];
    const uint8_t n = gaze_path(eye->state, rest, steps, FACE_PART_STEPS);
    eye->rest = rest;
    if (n > 0) {
        face_part_play(eye, steps, n);
    } else {
        face_part_set(eye, rest, 0);
    }
}


static void apply_rest(void) {
    const expression_t *e = fv.shown;
    const bool gazing = e->gaze && fv.gaze != NULL;
    eye_rest(&fv.eyeL, gazing ? fv.gaze : e->eyeL);
    eye_rest(&fv.eyeR, gazing ? fv.gaze : e->eyeR);
    if (!fv.typing) {
        face_part_rest(&fv.mouth, e->mouth, 0);
    } else {
        fv.mouth.rest = e->mouth;
    }
}


static void show_expression(const expression_t *e) {
    fv.shown = e;
    face_part_set(&fv.eyeL, NULL, 0);   // stop a blink under way, so the new eyes are not overwritten by its end
    face_part_set(&fv.eyeR, NULL, 0);
    apply_rest();
}


// ---- The layouts: the face alone, or beside the bubble, and the move between them ---------------------------

// Show the talk layout's base picture as the panel would show `at`: the talk picture covers more of her than the face
// picture, so it can stand in for every layout in between, scaled about the screen's centre
static void place_move_image(float cx, float cy, float s) {
    const layout_t *talk = fv.orient->talk;
    const float k = s / talk->s;
    lv_image_set_scale(fv.move, (uint32_t) (k * LV_SCALE_NONE + .5f));
    lv_obj_set_pos(fv.move, (int32_t) ((talk->cx - cx) * s), (int32_t) ((talk->cy - cy) * s));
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
    lv_obj_set_y(fv.label, 0);
    lv_obj_set_hidden(fv.bubble, false);
    fv.bubble_shown = true;
    fv.typing = true;
    fv.next_char_ms = lv_tick_get();
}


static void move_done(lv_anim_t *a) {
    (void) a;
    fv.moving = false;
    set_layout(fv.move_to);
    if (fv.move_to == fv.orient->talk && fv.text != NULL) {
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
    if (fv.layout == fv.orient->talk && !fv.moving) {
        start_typing();
    } else {
        start_move(fv.orient->talk);
    }
}


static void speech_tick(uint32_t now) {
    if (fv.typing) {
        if ((int32_t) (now - fv.next_char_ms) >= 0) {
            const size_t start = fv.typed;
            fv.typed = utf8_next(fv.text, fv.typed, fv.text_len);
            char c = fv.text[fv.typed];
            fv.text[fv.typed] = '\0';
            lv_label_set_text(fv.label, fv.text);
            fv.text[fv.typed] = c;
            // A text longer than the bubble scrolls by whole lines: its newest line stays at the bottom
            lv_obj_update_layout(fv.label);
            const int32_t room = lv_obj_get_height(fv.text_box), h = lv_obj_get_height(fv.label);
            lv_obj_set_y(fv.label, h > room ? room - h : 0);
            const bool cjk = (unsigned char) fv.text[start] >= 0xE3;   // its first byte: U+3000 and up
            fv.next_char_ms = now + 1000 / (cjk ? TYPE_CPS_CJK : TYPE_CPS);
        }
        if ((int32_t) (now - fv.next_mouth_ms) >= 0) {
            static const char *const SYLLABLES[] = {"a", "talk", "o", "talk", "a", "smile"};
            face_part_set(&fv.mouth, SYLLABLES[esp_random() % 6], 0);   // cuts, as drawn lip flaps
            fv.next_mouth_ms = now + rand_between(90, 150);
        }
        if (fv.typed >= fv.text_len) {
            fv.typing = false;
            face_part_rest(&fv.mouth, fv.shown->mouth, 0);
            uint32_t linger = LINGER_MS + LINGER_PER_CHAR_MS * (uint32_t) fv.text_len;
            fv.bubble_until = now + (linger < LINGER_MAX_MS ? linger : LINGER_MAX_MS);
        }
    } else if (fv.bubble_shown && (int32_t) (now - fv.bubble_until) >= 0) {
        fv.bubble_shown = false;
        lv_obj_set_hidden(fv.bubble, true);
        free(fv.text);
        fv.text = NULL;
        start_move(fv.orient->face);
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
    if (fv.orient->tail_up) {
        const int32_t tx = (a.x1 + a.x2) / 2;
        tri.p[0] = (lv_point_precise_t) {tx - 11, a.y1 + 1};
        tri.p[1] = (lv_point_precise_t) {tx, a.y1 - BUBBLE_TAIL};
        tri.p[2] = (lv_point_precise_t) {tx + 11, a.y1 + 1};
    } else {
        const int32_t ty = a.y1 + 70;
        tri.p[0] = (lv_point_precise_t) {a.x2 - 1, ty};
        tri.p[1] = (lv_point_precise_t) {a.x2 + BUBBLE_TAIL, ty + 10};
        tri.p[2] = (lv_point_precise_t) {a.x2 - 1, ty + 22};
    }
    lv_draw_triangle(lv_event_get_layer(e), &tri);
}


// ---- Touch ----------------------------------------------------------------------------------------------------

static void eyes_centre(int32_t *x, int32_t *y) {
    const face_image_t *l = face_pack_part(fv.layout->name, "eyeL", "closed");
    const face_image_t *r = face_pack_part(fv.layout->name, "eyeR", "closed");
    if (l == NULL || r == NULL) {
        *x = fv.orient->w / 2;
        *y = fv.orient->h / 3;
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


// A finger down: she looks at it
static void touch_press(lv_point_t p, uint32_t now) {
    fv.gaze = direction_to(p.x, p.y);
    fv.gaze_until = now + REACT_MS;
    fv.gaze_held = true;
    apply_rest();
}


// A tap: happy, or laughing now and then; three taps in a moment are a pat, and she is shy
static void touch_tap(lv_point_t p, uint32_t now) {
    fv.taps[0] = fv.taps[1];
    fv.taps[1] = fv.taps[2];
    fv.taps[2] = now;
    const bool pat = fv.taps[0] != 0 && now - fv.taps[0] < PAT_WINDOW_MS;
    record_touch(p.x, p.y, pat);
    if (pat) {
        fv.taps[0] = fv.taps[1] = fv.taps[2] = 0;
    }
    show_expression(find_expression(pat ? "shy" : (esp_random() % 3 == 0 ? "laugh" : "happy")));
    fv.react_until = now + REACT_MS;
}


static void screen_event_cb(lv_event_t *e) {
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        touch_press(p, lv_tick_get());
    } else {
        touch_tap(p, lv_tick_get());
    }
}


// ---- Her own life: blinking, glancing, the demo ---------------------------------------------------------------

static void blink(void) {
    // Cuts, as a drawn blink: a cross-fade between two drawings of her lids shows both at once
    static const face_step_t BLINK[] = {
        {"half", 0, 40}, {"closed", 0, 70}, {"half", 0, 40},
    };
    static const face_step_t DOUBLE[] = {
        {"half", 0, 40}, {"closed", 0, 60}, {"half", 0, 50}, {"closed", 0, 60}, {"half", 0, 40},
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
        show_expression(fv.expr);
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
        show_expression(fv.expr);
    }

    // Where she looks: told, at a touch, or around by herself now and then
    if (fv.gaze_held && (int32_t) (now - fv.gaze_until) >= 0) {
        fv.gaze_held = false;
        fv.gaze = NULL;
        fv.next_glance = now + rand_between(1500, 4000);
        apply_rest();
    } else if (!fv.gaze_held && (int32_t) (now - fv.next_glance) >= 0) {
        static const char *const AROUND[] = {NULL, NULL, "left", "right", "up", "down"};
        fv.gaze = fv.gaze == NULL ? AROUND[2 + esp_random() % 4] : NULL;
        fv.next_glance = now + (fv.gaze ? rand_between(700, 1800) : rand_between(2500, 7000));
        apply_rest();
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


static int load_rotation(void) {
    nvs_handle_t h;
    int32_t deg = FACE_ROTATION_DEFAULT;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, NVS_ROTATION, &deg);
        nvs_close(h);
    }
    return (deg == 0 || deg == 90 || deg == 180 || deg == 270) ? (int) deg : FACE_ROTATION_DEFAULT;
}


static void save_rotation(int deg) {
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i32(h, NVS_ROTATION, deg);
        nvs_commit(h);
        nvs_close(h);
    }
}


// Take everything off the screen: the pictures, the timers and animations that drive them, the touch handler
static void teardown(void) {
    fv.ready = false;
    if (fv.timer != NULL) {
        lv_timer_delete(fv.timer);
        fv.timer = NULL;
    }
    lv_anim_delete(&fv.eyeL, NULL);
    lv_anim_delete(&fv.eyeR, NULL);
    lv_anim_delete(&fv.mouth, NULL);
    lv_anim_delete(&fv.move_anim, NULL);
    free(fv.text);
    fv.text = NULL;
    if (fv.screen != NULL) {
        lv_obj_remove_event_cb(fv.screen, screen_event_cb);
        lv_obj_clean(fv.screen);
    }
}


static void show_message(const char *message) {
    lv_obj_t *label = lv_label_create(fv.screen);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, message);
    lv_obj_center(label);
}


// Build her face for the screen turned `deg` degrees. LVGL lock held
static void build(lv_obj_t *screen, int deg) {
    memset(&fv, 0, sizeof(fv));
    fv.screen = screen;
    fv.orient = (deg == 90 || deg == 270) ? &LANDSCAPE : &PORTRAIT;
    lv_display_set_rotation(lv_display_get_default(), deg == 0 ? LV_DISPLAY_ROTATION_0 :
                            deg == 90 ? LV_DISPLAY_ROTATION_90 : deg == 180 ? LV_DISPLAY_ROTATION_180 :
                            LV_DISPLAY_ROTATION_270);
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);

    const orientation_t *o = fv.orient;
    const face_image_t *face = face_pack_base(o->face->name), *talk = face_pack_base(o->talk->name);
    if (face == NULL || talk == NULL || face->dsc.header.w != o->w || face->dsc.header.h != o->h) {
        show_message("No face for this orientation in flash.\nUpload one to /face.");
        ESP_LOGE(TAG, "No face for %d degrees in the face pack", deg);
        return;
    }

    fv.base = image(screen);
    fv.move = image(screen);
    lv_image_set_src(fv.move, &talk->dsc);
    lv_image_set_pivot(fv.move, o->w / 2, o->h / 2);
    lv_image_set_antialias(fv.move, false);   // nearest pixel while she moves: smoothing the scale took most of a frame
    lv_obj_set_hidden(fv.move, true);

    fv.expr = fv.shown = &EXPRESSIONS[0];
    fv.layout = o->face;
    face_part_create(&fv.eyeL, screen, "eyeL", "open");
    face_part_create(&fv.eyeR, screen, "eyeR", "open");
    face_part_create(&fv.mouth, screen, "mouth", "smile");
    set_layout(o->face);

    fv.bubble = lv_obj_create(screen);
    lv_obj_remove_style_all(fv.bubble);
    lv_obj_set_pos(fv.bubble, o->bubble_x, o->bubble_y);
    lv_obj_set_size(fv.bubble, o->bubble_w, o->bubble_h);
    lv_obj_set_style_bg_color(fv.bubble, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(fv.bubble, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(fv.bubble, 18, 0);
    lv_obj_set_style_pad_all(fv.bubble, BUBBLE_PAD, 0);
    lv_obj_set_clickable(fv.bubble, false);
    lv_obj_set_scrollable(fv.bubble, false);
    lv_obj_add_event_cb(fv.bubble, bubble_draw_cb, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(fv.bubble, bubble_draw_cb, LV_EVENT_REFR_EXT_DRAW_SIZE, NULL);
    lv_obj_set_hidden(fv.bubble, true);
    // The text's box holds whole lines and clips the text that has scrolled out of it
    const lv_font_t *font = &font_bubble_20;
    const int32_t line_h = lv_font_get_line_height(font);
    fv.text_box = lv_obj_create(fv.bubble);
    lv_obj_remove_style_all(fv.text_box);
    lv_obj_set_size(fv.text_box, lv_pct(100), (o->bubble_h - 2 * BUBBLE_PAD) / line_h * line_h);
    lv_obj_set_clickable(fv.text_box, false);
    lv_obj_set_scrollable(fv.text_box, false);
    fv.label = lv_label_create(fv.text_box);
    lv_obj_set_width(fv.label, lv_pct(100));
    lv_obj_set_style_text_font(fv.label, font, 0);
    lv_obj_set_style_text_color(fv.label, lv_color_hex(0x262030), 0);
    lv_label_set_text(fv.label, "");

    lv_obj_add_event_cb(screen, screen_event_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(screen, screen_event_cb, LV_EVENT_CLICKED, NULL);

    const uint32_t now = lv_tick_get();
    fv.next_blink = now + 1500;
    fv.next_glance = now + 3000;
    fv.ready = true;
    fv.timer = lv_timer_create(tick_cb, TICK_MS, NULL);
    ESP_LOGI(TAG, "Her face is up, %s (%d degrees)", o == &LANDSCAPE ? "landscape" : "portrait", deg);
}


void face_view_create(lv_obj_t *screen) {
    build(screen, load_rotation());
}


bool face_view_express(const char *name) {
    const expression_t *e = find_expression(name);
    if (e == NULL || !fv.ready || !lvgl_port_lock(LOCK_MS)) {
        return false;
    }
    fv.expr = e;
    fv.react_until = 0;
    show_expression(e);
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
    apply_rest();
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
    if ((degrees != 0 && degrees != 90 && degrees != 180 && degrees != 270) || fv.screen == NULL ||
        !lvgl_port_lock(LOCK_MS)) {
        return false;
    }
    lv_obj_t *screen = fv.screen;
    teardown();
    build(screen, degrees);
    lvgl_port_unlock();
    save_rotation(degrees);
    return true;
}


void face_view_stop(const char *message) {
    if (fv.screen == NULL || !lvgl_port_lock(LOCK_MS)) {
        return;
    }
    teardown();
    show_message(message);
    lvgl_port_unlock();
}


bool face_view_touch(int32_t x, int32_t y, bool tap) {
    if (!fv.ready || !lvgl_port_lock(LOCK_MS)) {
        return false;
    }
    const lv_point_t p = {x, y};
    if (tap) {
        touch_tap(p, lv_tick_get());
    } else {
        touch_press(p, lv_tick_get());
    }
    lvgl_port_unlock();
    return true;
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
                     "{\"face\":true,\"orientation\":\"%s\",\"expression\":\"%s\",\"shown\":\"%s\",\"gaze\":\"%s\",\"layout\":\"%s\","
                     "\"moving\":%s,\"talking\":%s,\"bubble\":%s,\"demo\":%s}",
                     fv.orient == &LANDSCAPE ? "landscape" : "portrait", fv.expr->name, fv.shown->name, fv.gaze ? fv.gaze : "centre", fv.layout->name,
                     fv.moving ? "true" : "false", fv.typing ? "true" : "false", fv.bubble_shown ? "true" : "false",
                     fv.demo ? "true" : "false");
        lvgl_port_unlock();
    }
    return n < size ? n : size - 1;
}
