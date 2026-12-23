#include "face_view.h"
#include "rtt.h"
#include "standby.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_cfg.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "events.h"
#include "face_pack.h"
#include "face_layers.h"
#include "her_face.h"
#include "esp_heap_caps.h"
#include "bsp.h"
#include "lvgl_display.h"
#include "nvs.h"
#include "over_her.h"
#include "screen.h"

#define TAG "FaceView"

#define TICK_MS 10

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

#define TURN_PSRAM_LEFT (96 * 1024)     // PSRAM kept free after copying the layouts of a new orientation (ADR-013)
#define NVS_NAMESPACE "face"
#define NVS_ROTATION "rotation"

LV_FONT_DECLARE(font_bubble_20)   // Noto Sans SC, ASCII and GB2312 (tools/fonts/make_bubble_font.py)

// Typing: characters a second (Chinese is read slower), and how long the bubble stays after the last one
#define TYPE_CPS 17
#define TYPE_CPS_CJK 7
#define LINGER_MS 1500
#define LINGER_PER_CHAR_MS 40
#define LINGER_MAX_MS 6000

// A touch is something that happens to her, told in words (ADR-008): a finger that moves less than STROKE_PX is a
// tap, or held HOLD_MS a hold; taps on one place with less than TAPS_GAP_MS between them are told together
#define STROKE_PX 24
#define HOLD_MS 700
#define TAPS_GAP_MS 700

static uint16_t *layers_frame;      // the frame her layers are composed into, kept across turns of the screen
static lv_image_dsc_t layers_dsc;

// Kept across turns of the screen: the last touch, the turn
static volatile uint32_t last_touch_ms;
static volatile int rotation_deg;

#define DONE_MAX 16

static const char *const DEMO_LINES[] = {
    "Hi! I'm Xiaoman. This is my face on the turret's screen.",
    "Every part of me you see is a picture of me, swapped in pieces.",
    "Touch me, and I'll feel where.",
};

static struct {
    bool ready;
    const orientation_t *orient;
    lv_obj_t *screen, *base, *move, *bubble, *text_box, *label;
    lv_timer_t *timer;

    const layout_t *layout;
    bool moving;
    lv_anim_t move_anim;
    const layout_t *move_from, *move_to;

    char *text;
    size_t text_len, typed;
    bool typing;
    uint32_t next_char_ms, bubble_until;
    bool bubble_shown;

    bool demo;
    uint32_t next_demo;
    unsigned demo_at;

    struct {                        // the finger on the screen now
        bool down;
        lv_point_t start, last;
        int32_t travel;             // px, the farthest it went from where it began
        uint32_t since;
    } finger;
    struct {                        // taps not told yet: on one place, how many, the last one's time
        const char *place;
        unsigned n;
        uint32_t last;
    } taps;
} fv;


static SemaphoreHandle_t turn_lock;    // one turn of the screen at a time: each changes which layouts are in PSRAM

void face_view_start(void) {
    turn_lock = xSemaphoreCreateMutex();
    her_face_dress();
}


// Her bubble covers her but for its rounded corners
static void bubble_covers(bool shown) {
    const orientation_t *o = fv.orient;
    const lv_area_t inner = {o->bubble_x + 6, o->bubble_y + 6, o->bubble_x + o->bubble_w - 7,
                             o->bubble_y + o->bubble_h - 7};
    planes_cover(PLANE_BUBBLE, shown ? &inner : NULL);
}


// ---- The layouts: the face alone, or beside the bubble, and the move between them ---------------------------

// Show the talk layout's picture as the panel would show `at`: the talk picture covers more of her than the face
// picture, so it can stand in for every layout in between, scaled about the screen's centre. It is composed as she is
// when the move starts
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
    // A move to the talk layout ends on the picture it began with (start_move): only what changed since is composed
    const bool held = face_layers_holds(layout->name, layers_frame, fv.orient->w, fv.orient->h);
    if (!held) {
        face_layers_open(layout->name, layers_frame, fv.orient->w, fv.orient->h);
    }
    lv_obj_set_hidden(fv.base, false);
    lv_obj_set_hidden(fv.move, true);
    her_face_show(!held);
}


static void start_typing(void) {
    lv_label_set_text(fv.label, "");
    lv_obj_set_y(fv.label, 0);
    lv_obj_set_hidden(fv.bubble, false);
    bubble_covers(true);
    fv.bubble_shown = true;
    fv.typing = true;
    her_face_talking(true);
    fv.next_char_ms = lv_tick_get();
}


static void move_done(lv_anim_t *a) {
    (void) a;
    fv.moving = false;
    her_face_hold(false);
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
    if (planes_cover_all()) {
        move_done(NULL);                    // nobody sees it: straight to where it ends
        return;
    }
    // The move scales her as she is now (her expression, where she looks), composed at the talk layout, which covers
    // the most of her. At the talk layout already: what changed since, and what her bubble or a card kept from being
    // composed, which the move's picture shows
    const orientation_t *o = fv.orient;
    if (face_layers_holds(o->talk->name, layers_frame, o->w, o->h)) {
        const lv_area_t whole = {0, 0, o->w - 1, o->h - 1};
        lv_area_t done[DONE_MAX];
        her_face_show(false);
        face_layers_reveal(&whole, NULL, 0, done, DONE_MAX);
    } else {
        face_layers_open(o->talk->name, layers_frame, o->w, o->h);
        her_face_show(true);
    }
    lv_image_set_src(fv.move, &layers_dsc);
    fv.moving = true;
    her_face_hold(true);
    lv_obj_set_hidden(fv.base, true);
    lv_obj_set_hidden(fv.bubble, true);
    bubble_covers(false);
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
    if (planes_cover_all()) {
        return;                             // what she says waits for the page over her to go
    }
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
        her_face_talk(now);
        if (fv.typed >= fv.text_len) {
            fv.typing = false;
            her_face_talking(false);
            uint32_t linger = LINGER_MS + LINGER_PER_CHAR_MS * (uint32_t) fv.text_len;
            fv.bubble_until = now + (linger < LINGER_MAX_MS ? linger : LINGER_MAX_MS);
        }
    } else if (fv.bubble_shown && (int32_t) (now - fv.bubble_until) >= 0) {
        fv.bubble_shown = false;
        her_face_spoke(now);
        lv_obj_set_hidden(fv.bubble, true);
        bubble_covers(false);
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

static void tell_taps(void);

// Her touch map for the layout shown (`<layout>/touch` in her pack, made by touch_map.py): the screen in squares of
// `cell` px, each a place on her in words
#define PLACES_MAX 32
static struct {
    const layout_t *of;             // the layout it is for
    char *text;                     // its text, ours: the places point into it
    const char *places[PLACES_MAX];
    unsigned places_n;
    uint8_t *cells;
    int cell, w, h;
} touch_map;


static bool load_touch_map(void) {
    if (touch_map.of == fv.layout) {
        return touch_map.cells != NULL;
    }
    tell_taps();                    // its place is a name in the map that goes
    free(touch_map.text);
    free(touch_map.cells);
    memset(&touch_map, 0, sizeof touch_map);
    touch_map.of = fv.layout;
    char key[32];
    snprintf(key, sizeof key, "%s/touch", fv.layout->name);
    const face_image_t *t = face_pack_find(key);
    if (t == NULL) {
        return false;
    }
    const size_t n = t->dsc.data_size;
    touch_map.text = heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM);
    if (touch_map.text == NULL) {
        return false;
    }
    memcpy(touch_map.text, t->dsc.data, n);
    touch_map.text[n] = '\0';
    char *save = NULL;
    int row = 0;
    for (char *line = strtok_r(touch_map.text, "\n", &save); line != NULL; line = strtok_r(NULL, "\n", &save)) {
        if (strncmp(line, "cell ", 5) == 0) {
            touch_map.cell = atoi(line + 5);
            if (touch_map.cell <= 0) {
                break;
            }
            touch_map.w = (fv.orient->w + touch_map.cell - 1) / touch_map.cell;
            touch_map.h = (fv.orient->h + touch_map.cell - 1) / touch_map.cell;
            touch_map.cells = heap_caps_calloc((size_t) touch_map.w * touch_map.h, 1, MALLOC_CAP_SPIRAM);
        } else if (strncmp(line, "place ", 6) == 0 && touch_map.places_n < PLACES_MAX) {
            touch_map.places[touch_map.places_n++] = line + 6;
        } else if (strncmp(line, "row ", 4) == 0 && touch_map.cells != NULL && row < touch_map.h) {
            int x = 0;
            char *s = line + 4, *end;
            for (;;) {
                const long place = strtol(s, &end, 10);
                if (end == s) {
                    break;
                }
                const long count = strtol(end, &s, 10);
                if (s == end || place < 0 || (unsigned long) place >= touch_map.places_n) {
                    break;
                }
                for (long i = 0; i < count && x < touch_map.w; i++) {
                    touch_map.cells[row * touch_map.w + x++] = (uint8_t) place;
                }
            }
            row++;
        }
    }
    if (touch_map.cells == NULL || touch_map.places_n == 0) {
        ESP_LOGW(TAG, "Her touch map for %s can't be read", fv.layout->name);
        free(touch_map.cells);
        touch_map.cells = NULL;
        return false;
    }
    return true;
}


// Where on her a point of the screen is, in words ("your left cheek")
static const char *place_at(lv_point_t p) {
    if (!load_touch_map()) {
        return "your screen";
    }
    const int x = LV_CLAMP(0, p.x / touch_map.cell, touch_map.w - 1);
    const int y = LV_CLAMP(0, p.y / touch_map.cell, touch_map.h - 1);
    return touch_map.places[touch_map.cells[y * touch_map.w + x]];
}


static void tell_taps(void) {
    if (fv.taps.n == 0) {
        return;
    }
    if (fv.taps.n == 1) {
        events_add("someone tapped %s", fv.taps.place);
    } else if (fv.taps.n == 2) {
        events_add("someone tapped %s twice", fv.taps.place);
    } else {
        events_add("someone tapped %s %u times", fv.taps.place, fv.taps.n);
    }
    fv.taps.n = 0;
}


// A touch made: from `start` to `end`, the finger `travel` px at most from where it began, `ms` long
static void touched(lv_point_t start, lv_point_t end, int32_t travel, uint32_t ms, uint32_t now) {
    standby_activity("someone touched it");
    last_touch_ms = now;
    if (travel < STROKE_PX && ms < HOLD_MS) {
        const char *place = place_at(start);
        if (fv.taps.n > 0 && (fv.taps.place != place || now - fv.taps.last >= TAPS_GAP_MS)) {
            tell_taps();
        }
        fv.taps.place = place;
        fv.taps.n++;
        fv.taps.last = now;
        return;
    }
    tell_taps();
    if (travel < STROKE_PX) {
        const unsigned s = (ms + 500) / 1000;
        events_add("someone held a finger on %s for %u second%s", place_at(start), s ? s : 1, s > 1 ? "s" : "");
        return;
    }
    const char *from = place_at(start), *to = place_at(end);
    if (from == to) {
        events_add("someone stroked %s", from);
    } else {
        events_add("someone stroked you from %s to %s", from, to);
    }
}


static void screen_event_cb(lv_event_t *e) {
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    const uint32_t now = lv_tick_get();
    last_touch_ms = now;
    switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED:
        standby_activity("someone touched it");
        fv.finger.down = true;
        fv.finger.start = fv.finger.last = p;
        fv.finger.travel = 0;
        fv.finger.since = now;
        break;
    case LV_EVENT_PRESSING: {
        if (!fv.finger.down) {
            break;
        }
        fv.finger.last = p;
        const int32_t d = LV_MAX(abs(p.x - fv.finger.start.x), abs(p.y - fv.finger.start.y));
        fv.finger.travel = LV_MAX(fv.finger.travel, d);
        break;
    }
    default:                        // released, or lost
        if (fv.finger.down) {
            fv.finger.down = false;
            touched(fv.finger.start, fv.finger.last, fv.finger.travel, now - fv.finger.since, now);
        }
        break;
    }
}

static void demo_tick(uint32_t now) {
    if (!fv.demo || (int32_t) (now - fv.next_demo) < 0 || fv.typing || fv.bubble_shown || fv.moving) {
        return;
    }
    fv.demo_at++;
    if (fv.demo_at % 4 == 0) {
        say(DEMO_LINES[(fv.demo_at / 4) % (sizeof(DEMO_LINES) / sizeof(DEMO_LINES[0]))]);
    } else {
        her_face_show_nth(fv.demo_at, now);
    }
    fv.next_demo = now + 3500;
}


static void tick_cb(lv_timer_t *t) {
    (void) t;
    const uint32_t now = lv_tick_get();
    if (fv.taps.n > 0 && now - fv.taps.last >= TAPS_GAP_MS) {
        tell_taps();
    }
    const bool runs = fv.ready && !her_face_dark();
    if (runs && fv.moving && planes_cover_all()) {
        lv_anim_delete(&fv.move_anim, move_exec);   // covered part way: the move ends now
        move_done(NULL);
    }
    her_face_tick(now, fv.typing || fv.bubble_shown);
    if (runs) {
        speech_tick(now);
        demo_tick(now);
    }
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
    her_face_end();
    if (fv.timer != NULL) {
        lv_timer_delete(fv.timer);
        fv.timer = NULL;
    }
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
    rotation_deg = deg;
    fv.screen = screen;
    fv.orient = (deg == 90 || deg == 270) ? &LANDSCAPE : &PORTRAIT;
    lv_display_set_rotation(lv_display_get_default(), deg == 0 ? LV_DISPLAY_ROTATION_0 :
                            deg == 90 ? LV_DISPLAY_ROTATION_90 : deg == 180 ? LV_DISPLAY_ROTATION_180 :
                            LV_DISPLAY_ROTATION_270);
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(screen, false);

    const orientation_t *o = fv.orient;
    char meta[24];
    snprintf(meta, sizeof(meta), "%s/meta", o->face->name);
    char talk_meta[24];
    snprintf(talk_meta, sizeof(talk_meta), "%s/meta", o->talk->name);
    const bool ok = face_pack_find(meta) != NULL && face_pack_find(talk_meta) != NULL;
    if (ok && layers_frame == NULL) {
        layers_frame = heap_caps_malloc((size_t) o->w * o->h * 2, MALLOC_CAP_SPIRAM);
    }
    if (!ok || layers_frame == NULL) {
        show_message("No face for this orientation in flash.\nUpload one to /face.");
        ESP_LOGE(TAG, "No face for %d degrees in the face pack", deg);
        return;
    }
    fv.base = image(screen);
    if (!her_face_begin(fv.base)) {
        show_message("The face in flash has no expressions.");
        return;
    }
    layers_dsc = (lv_image_dsc_t) {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = o->w, .h = o->h,
                   .stride = (uint32_t) o->w * 2},
        .data_size = (uint32_t) o->w * o->h * 2,
        .data = (const uint8_t *) layers_frame,
    };

    lv_image_set_src(fv.base, &layers_dsc);
    fv.move = image(screen);
    lv_image_set_pivot(fv.move, o->w / 2, o->h / 2);
    lv_image_set_antialias(fv.move, false);   // nearest pixel while she moves: smoothing the scale took most of a frame
    lv_obj_set_hidden(fv.move, true);

    fv.layout = o->face;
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
    planes_cover(PLANE_BUBBLE, NULL);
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
    lv_obj_add_event_cb(screen, screen_event_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(screen, screen_event_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(screen, screen_event_cb, LV_EVENT_PRESS_LOST, NULL);

    fv.ready = true;
    fv.timer = lv_timer_create(tick_cb, TICK_MS, NULL);
    ESP_LOGI(TAG, "Her face is up, %s (%d degrees)", o == &LANDSCAPE ? "landscape" : "portrait", deg);
}


// An expression asked for is on her face now: her round trip's record (ADR-012)
static void shown(const char *name) {
    rtt_applied(strcmp(name, "thinking") == 0 ? RTT_THINK : RTT_FACE);
}


// Her face on its own object filling the screen: building her again (a turn of the screen) clears only it, and what
// is drawn over her (the power button's menu, the settings) stays
void face_view_create(lv_obj_t *screen) {
    lv_obj_t *host = lv_obj_create(screen);
    lv_obj_remove_style_all(host);
    lv_obj_set_size(host, lv_pct(100), lv_pct(100));
    lv_obj_set_clickable(host, true);   // her touches
    her_face_on_shown(shown);
    build(host, load_rotation());
}


bool face_view_showing(void) {
    return fv.typing || fv.bubble_shown || fv.demo;
}

static void do_bright(void *arg) {
    (void) arg;
    if (!her_face_dark()) {
        set_display_brightness(&io_handle, display_brightness());
    }
}

void face_view_brightness(uint8_t pct) {
    if (display_brightness_keep(pct)) {
        screen_run(do_bright, NULL, 0);
    }
}



int face_view_rotation(void) {
    return rotation_deg;
}


uint32_t face_view_touch_ago_ms(void) {
    return last_touch_ms == 0 ? UINT32_MAX : lv_tick_get() - last_touch_ms;
}

static void do_say(void *arg) {
    char *text = *(char **) arg;
    if (fv.ready) {
        say(text);
        rtt_applied(RTT_WORDS);
    }
    free(text);
}

void face_view_say(const char *text) {
    char *copy = strdup(text);
    if (copy != NULL && !screen_run(do_say, &copy, sizeof copy)) {
        free(copy);
    }
}


static void do_demo(void *arg) {
    if (fv.ready) {
        fv.demo = *(bool *) arg;
        fv.next_demo = lv_tick_get();
    }
}

void face_view_demo(bool on) {
    screen_run(do_demo, &on, sizeof on);
}


static void do_rotate(void *arg) {
    if (fv.screen != NULL) {
        lv_obj_t *screen = fv.screen;
        teardown();
        build(screen, *(int *) arg);
    }
}

// The layouts of the screen turned `deg` degrees (landscape: "face" and "talk"; portrait: "portrait")
static int layouts_of(int deg, const char *names[2]) {
    const orientation_t *o = (deg == 90 || deg == 270) ? &LANDSCAPE : &PORTRAIT;
    names[0] = o->face->name;
    names[1] = o->talk->name;
    return o->face == o->talk ? 1 : 2;
}

void face_view_keep_orientation(void) {
    const char *names[2];
    face_pack_keep_only(names, layouts_of(rotation_deg, names));
}

// A turn: on the caller's task, which may read flash, the new orientation's layouts are copied into PSRAM; then her
// face is built for it on the screen's task; then the old orientation's are let go (ADR-013)
bool face_view_rotate(int degrees) {
    if ((degrees != 0 && degrees != 90 && degrees != 180 && degrees != 270) || turn_lock == NULL) {
        return false;
    }
    xSemaphoreTake(turn_lock, portMAX_DELAY);
    const char *names[2];
    const int n = layouts_of(degrees, names);
    const esp_err_t err = face_pack_load(names, n, TURN_PSRAM_LEFT);
    bool ok = err == ESP_OK && screen_run_wait(do_rotate, &degrees, sizeof degrees, 5000);
    if (ok) {
        face_pack_keep_only(names, n);
        save_rotation(degrees);     // on the caller's task: the screen's must not write flash
    } else {
        ESP_LOGW(TAG, "No turn to %d degrees: %s", degrees, err != ESP_OK ? esp_err_to_name(err) : "her screen is busy");
    }
    xSemaphoreGive(turn_lock);
    return ok;
}


static void do_stop(void *arg) {
    if (fv.screen != NULL) {
        teardown();
        show_message(*(const char **) arg);
    }
}

void face_view_stop(const char *message) {
    if (!screen_run_wait(do_stop, &message, sizeof message, 2000)) {
        ESP_LOGW(TAG, "Her face not taken off the screen in 2 s");
    }
}


typedef struct {
    lv_point_t from, to;
    uint32_t ms;
} touch_t;

static void do_touch(void *arg) {
    const touch_t *t = arg;
    bool waking = false;
    if (fv.ready && !standby_waking_touch(true, &waking)) {
        touched(t->from, t->to, LV_MAX(abs(t->to.x - t->from.x), abs(t->to.y - t->from.y)), t->ms, lv_tick_get());
    }
}

bool face_view_touch(int32_t x, int32_t y, int32_t to_x, int32_t to_y, uint32_t ms) {
    const touch_t t = {.from = {x, y}, .to = {to_x, to_y}, .ms = ms};
    return fv.ready && screen_run(do_touch, &t, sizeof t);
}


size_t face_view_status(char *buf, size_t size) {
    char her[320];
    if (!her_face_status(her, sizeof her)) {
        return snprintf(buf, size, "{\"face\":false}");
    }
    const layout_t *layout = fv.layout;
    const size_t n = snprintf(buf, size,
                     "{\"face\":true,%s,\"orientation\":\"%s\",\"layout\":\"%s\",\"moving\":%s,\"talking\":%s,\"bubble\":%s,"
                     "\"demo\":%s}",
                     her, fv.orient == &LANDSCAPE ? "landscape" : "portrait", layout ? layout->name : "",
                     fv.moving ? "true" : "false", fv.typing ? "true" : "false", fv.bubble_shown ? "true" : "false",
                     fv.demo ? "true" : "false");
    return n < size ? n : size - 1;
}
