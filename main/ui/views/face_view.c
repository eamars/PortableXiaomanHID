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
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "events.h"
#include "face_pack.h"
#include "face_layers.h"
#include "esp_heap_caps.h"
#include "bsp.h"
#include "lvgl_display.h"
#include "nvs.h"
#include "planes.h"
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

// An emotion she shows lasts this long, or while she speaks and this long after her words leave the bubble; then her
// face goes back to her mood (ADR-004)
#define EMOTION_MS 20000

// Faces nobody holds for long: each shows for a moment, then settles into a face she can keep (NULL: back to the one
// she showed before it). What her face rests on, an emotion or her mood, is never one of these, so she is never left
// with her eyes shut in a smile, or wide in surprise, for minutes (ADR-004)
typedef struct {
    const char *name, *settle;
    uint16_t ms;
} moment_t;

typedef struct {
    const char *name;
    const char *eyeL, *eyeR, *mouth;
    bool gaze;                      // she looks around with this expression
    const char *brows, *face;       // a face of layers: the seed of her brows and of her skin
    float turn_x, turn_y;           // a face of layers: her head's small turn with it (as look_t's)
} expression_t;

// Her expressions come with her face: each part's seed, from the pack's "expressions"
#define LAYERED_EXPRESSIONS_MAX 32
static expression_t layered_expressions[LAYERED_EXPRESSIONS_MAX];
static char layered_names[2048];

// Where she looks, on a face of layers: her irises (a share of her eye whites) and a small turn of her head with them
typedef struct {
    const char *name;
    float gaze_x, gaze_y, turn_x, turn_y;
} look_t;

#define LAYERS_STATS_MS 10000

// Her animation (ADR-007): how she blinks, looks, talks and changes, made on the computer (tools/face_bake/animation.json)
// and read from a face of layers' pack ("animation"). These are its defaults, for a face without one
typedef struct {
    const char *lid;
    uint16_t ms;
} lid_step_t;
#define ANIM_STEPS_MAX 8
#define ANIM_LOOKS_MAX 8
#define ANIM_TALK_MAX 12
#define ANIM_MOMENTS_MAX 12
typedef struct {
    lid_step_t once[ANIM_STEPS_MAX], twice[ANIM_STEPS_MAX];   // a blink and a double blink: her lids, each so long
    uint8_t once_n, twice_n, double_in;                       // one blink in double_in is double
    uint16_t blink_every[2];                                  // ms between blinks, from and to
    float dip_down, dip_in;                                   // her irises under her lids: shares of the eye white's width
    look_t looks[ANIM_LOOKS_MAX];
    uint8_t looks_n;
    uint16_t glance_look[2], glance_rest[2], glance_after[2]; // ms aside, at you, and first after a look she was told
    uint16_t talk_every[2];                                   // ms between her talking mouths
    const char *talk[ANIM_TALK_MAX];                          // NULL: her expression's own mouth
    uint8_t talk_n;
    moment_t moments[ANIM_MOMENTS_MAX];
    uint8_t moments_n;
    float ease;                                               // of the way left each tick: glides, gaze, head
    const char *pass_lid;                                     // an eye opening or shutting shows these lids
    uint16_t pass_ms;
    float blush_s;                                            // her blush comes and goes over this long
    uint16_t wear_ms;                                         // a change of what she wears takes this long (ADR-013)
} animation_t;
static const animation_t ANIMATION = {
    .once = {{"sleepy", 40}, {"closed", 70}, {"sleepy", 50}}, .once_n = 3,
    .twice = {{"sleepy", 40}, {"closed", 70}, {"sleepy", 50}, {"closed", 60}, {"sleepy", 40}}, .twice_n = 5,
    .double_in = 7, .blink_every = {2500, 6000}, .dip_down = .10f, .dip_in = .04f,
    .looks = {{"left", -.2f, 0, -1, 0}, {"right", .2f, 0, 1, 0}, {"up", 0, -.15f, 0, -1}, {"down", 0, .12f, 0, 1}},
    .looks_n = 4, .glance_look = {700, 1800}, .glance_rest = {2500, 7000}, .glance_after = {1500, 4000},
    .talk_every = {90, 150}, .talk = {"talk_a", "talk", "surprised", "talk", "talk_a", NULL}, .talk_n = 6,
    .moments = {{"happy", "smile", 2500}, {"laugh", "smile", 2000}, {"wink", "smile", 700}, {"surprised", NULL, 1500},
                {"dizzy", NULL, 2500}},
    .moments_n = 5, .ease = .12f, .pass_lid = "sleepy", .pass_ms = 50, .blush_s = .3f, .wear_ms = 800,
};
static animation_t anim;
static char anim_text[1536];

static uint16_t *layers_frame;      // the frame her layers are composed into, kept across turns of the screen
static lv_image_dsc_t layers_dsc;

// Her body (ADR-004), kept across turns of the screen: the motion her body service last felt, in the screen's frame
// (across, m/s² without gravity; hang: gravity's share across), whether she sleeps, the last touch, the turn
static volatile float motion_ax, motion_hang;
static volatile bool asleep;
static volatile uint32_t last_touch_ms;
static volatile int rotation_deg;

// Her bangs follow the motion as a spring: pulled toward where the motion pushes them (against the acceleration across
// the screen, and down along gravity) and swinging there. Her head is one piece with her body: it does not move; the
// bangs bend from their roots (face_layers)
#define HAIR_HZ 2.0f                // how fast they swing
#define HAIR_DAMPING 0.45f          // how soon they settle (1: no swing back)
#define HAIR_PX_PER_MS2 1.6f
#define HAIR_HANG_PX 10.f           // with the screen on its side, toward the ground
#define HAIR_MAX_PX 14.f
#define HAIR_REDRAW_PX 0.75f
#define MOTION_DEADBAND 0.2f        // m/s²: below this the chip's noise, not motion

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

    const expression_t *exprs;      // her expressions, from her face pack
    size_t expr_count;
    const char *mouth_now;          // layers: her mouth while she talks, else NULL
    float look[4], look_to[4];      // layers: gaze x, y and turn x, y, now and where they are going
    float iris_off[2][2];           // layers: px each iris (left, right) is still off its own place, across and down
    float brow_off[2][2];           // layers: the same for each brow
    bool pass[2];                   // layers: an eye opening or shutting, shown half-shut until pass_until
    uint32_t pass_until;
    float blush;                    // layers: how much of blush_face's skin shows over her calm skin, 0 to 1
    const char *blush_face;
    float under;                    // how much of under_face's skin shows: the blush before blush_face's, fading out
    const char *under_face;
    float hair, hair_v;             // layers: her bangs' swing, px and px/s
    int16_t sway_px;                // as last drawn, rounded
    uint32_t spring_ms;
    uint8_t blink_step, blink_steps;
    const lid_step_t *blink_seq;    // layers: the blink under way
    uint32_t blink_until, next_layers_stats;

    const expression_t *mood;       // what her face rests on: her mood's expression
    const expression_t *expr;       // her mood, or an emotion she showed, until emotion_until
    const expression_t *shown;      // expr, or a moment (laugh, wink...) until react_until
    uint32_t react_until;
    uint32_t emotion_until;         // 0: no emotion, expr is her mood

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


// Her random choices (blinks, glances, talking mouths): the chip's, or a fixed sequence from a seed while her clock is
// stopped for recording (face_view_fix), so a recording can be made again, here or on the computer (animate.py)
static uint32_t fixed_rng;

static uint32_t face_random(void) {
    if (fixed_rng == 0) {
        return esp_random();
    }
    fixed_rng ^= fixed_rng << 13;   // xorshift32
    fixed_rng ^= fixed_rng >> 17;
    fixed_rng ^= fixed_rng << 5;
    return fixed_rng;
}


// A range her pack wrote backwards is its start (one random number is taken either way: the sequence stays the
// computer's, animate.py)
static uint32_t rand_between(uint32_t lo, uint32_t hi) {
    const uint32_t r = face_random();
    return hi > lo ? lo + r % (hi - lo + 1) : lo;
}


static const expression_t *find_expression(const char *name) {
    for (size_t i = 0; i < fv.expr_count; i++) {
        if (strcmp(fv.exprs[i].name, name) == 0) {
            return &fv.exprs[i];
        }
    }
    return NULL;
}


// ---- A face of layers -----------------------------------------------------------------------------------------

// Her expressions from the pack: a line each, "name eyeL eyeR brows mouth face gaze [turn_x turn_y]"
static size_t load_layered_expressions(void) {
    const face_image_t *t = face_pack_find("expressions");
    if (t == NULL) {
        return 0;
    }
    const size_t len = t->dsc.data_size < sizeof(layered_names) - 1 ? t->dsc.data_size : sizeof(layered_names) - 1;
    memcpy(layered_names, t->dsc.data, len);
    layered_names[len] = '\0';
    size_t n = 0;
    char *save = NULL;
    for (char *line = strtok_r(layered_names, "\n", &save); line != NULL && n < LAYERED_EXPRESSIONS_MAX;
         line = strtok_r(NULL, "\n", &save)) {
        char *f[9], *s2 = NULL;
        int k = 0;
        for (char *w = strtok_r(line, " ", &s2); w != NULL && k < 9; w = strtok_r(NULL, " ", &s2)) {
            f[k++] = w;
        }
        if (k >= 7) {
            layered_expressions[n++] = (expression_t) {f[0], f[1], f[2], f[4], f[6][0] == '1', f[3], f[5],
                                                       k == 9 ? strtof(f[7], NULL) : 0, k == 9 ? strtof(f[8], NULL) : 0};
        }
    }
    return n;
}


// Her animation from the pack: a line each, its first word saying what it is (tools/face_bake/animation.py). What a
// line does not say keeps its default
static void load_animation(void) {
    anim = ANIMATION;
    const face_image_t *t = face_pack_find("animation");
    if (t == NULL) {
        return;
    }
    const size_t len = t->dsc.data_size < sizeof(anim_text) - 1 ? t->dsc.data_size : sizeof(anim_text) - 1;
    memcpy(anim_text, t->dsc.data, len);
    anim_text[len] = '\0';
    char *save = NULL;
    for (char *line = strtok_r(anim_text, "\n", &save); line != NULL; line = strtok_r(NULL, "\n", &save)) {
        char *w[2 + 2 * ANIM_STEPS_MAX], *s2 = NULL;
        int n = 0;
        for (char *x = strtok_r(line, " ", &s2); x != NULL && n < (int) (sizeof(w) / sizeof(w[0]));
             x = strtok_r(NULL, " ", &s2)) {
            w[n++] = x;
        }
        if (n == 0) {
            continue;
        }
        const char *k = w[0];
        const char *none = "-";
        if ((strcmp(k, "blink") == 0 || strcmp(k, "blink2") == 0) && n >= 3) {
            lid_step_t *steps = k[5] ? anim.twice : anim.once;
            uint8_t m = 0;
            for (int i = 1; i + 1 < n && m < ANIM_STEPS_MAX; i += 2) {
                steps[m++] = (lid_step_t) {w[i], (uint16_t) atoi(w[i + 1])};
            }
            *(k[5] ? &anim.twice_n : &anim.once_n) = m;
        } else if (strcmp(k, "blink_every") == 0 && n >= 4) {
            anim.blink_every[0] = atoi(w[1]);
            anim.blink_every[1] = atoi(w[2]);
            anim.double_in = atoi(w[3]);
        } else if (strcmp(k, "dip") == 0 && n >= 3) {
            anim.dip_down = strtof(w[1], NULL);
            anim.dip_in = strtof(w[2], NULL);
        } else if (strcmp(k, "look") == 0 && n >= 6) {
            if (anim.looks_n == ANIMATION.looks_n && anim.looks[0].name == ANIMATION.looks[0].name) {
                anim.looks_n = 0;                                 // the pack's looks replace the defaults
            }
            if (anim.looks_n < ANIM_LOOKS_MAX) {
                anim.looks[anim.looks_n++] = (look_t) {w[1], strtof(w[2], NULL), strtof(w[3], NULL), strtof(w[4], NULL),
                                                       strtof(w[5], NULL)};
            }
        } else if (strcmp(k, "glance") == 0 && n >= 7) {
            uint16_t *g[] = {&anim.glance_look[0], &anim.glance_look[1], &anim.glance_rest[0], &anim.glance_rest[1],
                             &anim.glance_after[0], &anim.glance_after[1]};
            for (int i = 0; i < 6; i++) {
                *g[i] = atoi(w[i + 1]);
            }
        } else if (strcmp(k, "talk") == 0 && n >= 4) {
            anim.talk_every[0] = atoi(w[1]);
            anim.talk_every[1] = atoi(w[2]);
            anim.talk_n = 0;
            for (int i = 3; i < n && anim.talk_n < ANIM_TALK_MAX; i++) {
                anim.talk[anim.talk_n++] = strcmp(w[i], none) == 0 ? NULL : w[i];
            }
        } else if (strcmp(k, "moment") == 0 && n >= 4) {
            if (anim.moments_n == ANIMATION.moments_n && anim.moments[0].name == ANIMATION.moments[0].name) {
                anim.moments_n = 0;                               // the pack's moments replace the defaults
            }
            if (anim.moments_n < ANIM_MOMENTS_MAX) {
                anim.moments[anim.moments_n++] = (moment_t) {w[1], strcmp(w[2], none) == 0 ? NULL : w[2],
                                                             (uint16_t) atoi(w[3])};
            }
        } else if (strcmp(k, "ease") == 0 && n >= 2) {
            anim.ease = strtof(w[1], NULL);
        } else if (strcmp(k, "pass") == 0 && n >= 3) {
            anim.pass_lid = w[1];
            anim.pass_ms = atoi(w[2]);
        } else if (strcmp(k, "blush") == 0 && n >= 2) {
            anim.blush_s = atoi(w[1]) / 1000.f;
        } else if (strcmp(k, "wear") == 0 && n >= 2) {
            anim.wear_ms = (uint16_t) atoi(w[1]);
        }
    }
    ESP_LOGI(TAG, "Animation from the pack: blinks of %u and %u lids, %u looks, %u talking mouths, %u moments",
             anim.once_n, anim.twice_n, anim.looks_n, anim.talk_n, anim.moments_n);
}


// ---- Her wardrobe (ADR-013), kept across turns of the screen: what her pack offers (its `wardrobe` text), what she
// wears, and the change under way. A pack without one leaves it empty, and her `body` is drawn as it was. The worn
// items' images are in PSRAM (face_pack_wear); the others stay in flash. What she wears is kept in NVS, per character.
// Copying an item out of flash and keeping it in NVS are flash work, which a task with its stack in PSRAM may not do:
// they are done at start (face_view_start) and by the settings' task (face_view_wear); the screen's task only
// shows the change, and lets an item go (each worn state holds one face_pack_wear of its items)

#define WARDROBE_MAX 16
#define ITEM_LEN 24
#define TURN_PSRAM_LEFT (96 * 1024)         // the same, after copying the layouts of a new orientation
#define WEAR_PSRAM_LEFT (96 * 1024)         // PSRAM kept free after putting something on: twice the rest's peak (ADR-013)
#define WARDROBE_NVS "wardrobe"
#define RELEASE_MAX 8

static const char *const KIND_NAME[WEAR_KINDS] = {"outfit", "accessory", "makeup"};

typedef struct {
    char name[ITEM_LEN];
    uint8_t kind;                   // wear_kind_t
    const char *words;              // what it is, in the pack's text
} wear_item_t;

static struct {
    wear_item_t items[WARDROBE_MAX];
    int n;
    char own[ITEM_LEN];             // her own outfit: worn unless told otherwise
    char worn[WEAR_KINDS][ITEM_LEN];    // what she wears of each kind ("" for none: no accessory, no makeup)
    char from[ITEM_LEN];            // through a change: what she wore before ("" for none)
    bool changing;                  // a change under way, of change_kind
    uint8_t change_kind;
    uint32_t change_at;
    uint8_t wear_new, wear_old;
    char key[WEAR_KINDS][16];       // her NVS keys, by her pack's name
    char chosen[WEAR_KINDS][ITEM_LEN];  // what she was last told to wear (settings' task)
    // Items taken off, let go once a frame without them is composed: the composer keeps the last frame's layers, and
    // composes from them again where a plane uncovers her
    char release[RELEASE_MAX][ITEM_LEN];
    uint32_t release_after[RELEASE_MAX];
    uint32_t composed;              // frames composed (layers_show)
} wr;

static const wear_item_t *find_item(const char *name) {
    for (int i = 0; i < wr.n; i++) {
        if (strcmp(wr.items[i].name, name) == 0) {
            return &wr.items[i];
        }
    }
    return NULL;
}

static SemaphoreHandle_t turn_lock;    // one turn of the screen at a time: each changes which layouts are in PSRAM

void face_view_start(void) {
    turn_lock = xSemaphoreCreateMutex();
    const char *text = face_pack_text("wardrobe");
    const char *name = face_pack_text("name");
    if (text == NULL) {
        return;
    }
    // A line an item: "<kind> <name>[ own]: <words>"
    static char lines[1024];
    snprintf(lines, sizeof lines, "%s", text);
    char *save = NULL;
    for (char *line = strtok_r(lines, "\n", &save); line != NULL && wr.n < WARDROBE_MAX; line = strtok_r(NULL, "\n", &save)) {
        char *colon = strchr(line, ':');
        if (colon == NULL) {
            continue;
        }
        *colon = '\0';
        char kind[12], item[ITEM_LEN], own[8] = "";
        if (sscanf(line, "%11s %23s %7s", kind, item, own) < 2) {
            continue;
        }
        int k = 0;
        while (k < WEAR_KINDS && strcmp(kind, KIND_NAME[k]) != 0) {
            k++;
        }
        if (k == WEAR_KINDS) {
            continue;                                   // a kind this firmware does not draw
        }
        wear_item_t *it = &wr.items[wr.n++];
        snprintf(it->name, sizeof it->name, "%s", item);
        it->kind = (uint8_t) k;
        it->words = colon + 1 + (colon[1] == ' ');
        if (strcmp(own, "own") == 0) {
            snprintf(wr.own, sizeof wr.own, "%s", item);
        }
    }
    static const char KEY_LETTER[WEAR_KINDS] = {'o', 'a', 'm'};
    for (int k = 0; k < WEAR_KINDS; k++) {
        snprintf(wr.key[k], sizeof wr.key[k], "%c_%.12s", KEY_LETTER[k], name ? name : "her");
    }
    snprintf(wr.worn[WEAR_OUTFIT], ITEM_LEN, "%s", wr.own);
    nvs_handle_t h;
    if (nvs_open(WARDROBE_NVS, NVS_READONLY, &h) == ESP_OK) {
        for (int k = 0; k < WEAR_KINDS; k++) {
            char v[ITEM_LEN];
            size_t len = sizeof v;
            if (nvs_get_str(h, wr.key[k], v, &len) == ESP_OK && find_item(v) && find_item(v)->kind == k) {
                snprintf(wr.worn[k], ITEM_LEN, "%s", v);
            }
        }
        nvs_close(h);
    }
    if (face_pack_wear(wr.worn[WEAR_OUTFIT], WEAR_PSRAM_LEFT) != ESP_OK) {
        snprintf(wr.worn[WEAR_OUTFIT], ITEM_LEN, "%s", wr.own);
        face_pack_wear(wr.own, 0);                      // her own outfit, whatever room is left: else no body at all
    }
    for (int k = WEAR_ACCESSORY; k < WEAR_KINDS; k++) {
        if (wr.worn[k][0] && face_pack_wear(wr.worn[k], WEAR_PSRAM_LEFT) != ESP_OK) {
            wr.worn[k][0] = '\0';
        }
    }
    memcpy(wr.chosen, wr.worn, sizeof wr.chosen);
    ESP_LOGI(TAG, "Her wardrobe: %d items; she wears %s, accessory \"%s\", makeup \"%s\"", wr.n,
             wr.worn[WEAR_OUTFIT], wr.worn[WEAR_ACCESSORY], wr.worn[WEAR_MAKEUP]);
}

// Let go what was taken off before the last frame composed. Not during a move: its frame was composed before, and the
// composer keeps that frame's layers
static void release_due(void) {
    for (int i = 0; i < RELEASE_MAX && !fv.moving; i++) {
        if (wr.release[i][0] && (int32_t) (wr.composed - wr.release_after[i]) > 0) {
            face_pack_unwear(wr.release[i]);
            wr.release[i][0] = '\0';
        }
    }
}

static void release_later(const char *item) {
    for (int i = 0; i < RELEASE_MAX && item[0]; i++) {
        if (!wr.release[i][0]) {
            snprintf(wr.release[i], ITEM_LEN, "%s", item);
            wr.release_after[i] = wr.composed;
            return;
        }
    }
    if (item[0]) {
        face_pack_unwear(item);     // no room to wait: let go now (only many changes within a frame come here)
    }
}

// The change under way ended: what she wore before is let go once it is no longer drawn
static void wear_done(void) {
    if (wr.changing) {
        wr.changing = false;
        release_later(wr.from);
        wr.from[0] = '\0';
        wr.wear_new = 255;
        wr.wear_old = 0;
    }
}

// Through a change: the new item's opacity and the old one's (render.wear_opa: the new fades in over the old in the
// first half, the old fades out in the second, so nothing behind them shows through)
static bool wear_step(uint32_t now) {
    release_due();
    if (!wr.changing) {
        return false;
    }
    const uint32_t t = now - wr.change_at;
    if (t >= anim.wear_ms) {
        wear_done();
        return true;
    }
    const uint32_t a = t * 510 / anim.wear_ms, b = (anim.wear_ms - t) * 510 / anim.wear_ms;
    wr.wear_new = a > 255 ? 255 : (uint8_t) a;
    wr.wear_old = b > 255 ? 255 : (uint8_t) b;
    return true;
}


// Compose what changed and have LVGL redraw it
// What is over her (planes.h) is not composed, nor redrawn: it is composed when it is uncovered
#define DONE_MAX 16

static void layers_show(bool all) {
    if (fv.moving) {
        return;                             // the move draws itself
    }
    const expression_t *e = fv.shown;
    const char *lid = fv.blink_step < fv.blink_steps ? fv.blink_seq[fv.blink_step].lid : NULL;
    const char *eye[2] = {e->eyeL, e->eyeR};
    for (int i = 0; i < 2; i++) {
        float x, y;
        if (lid != NULL && face_layers_iris(eye[i], i, &x, &y)) {
            eye[i] = lid;                   // a blink shuts an open eye; one shut already (a wink) stays as it is
        } else if (fv.pass[i]) {
            eye[i] = anim.pass_lid;
        }
    }
    const face_layers_state_t st = {
        .eyeL = eye[0], .eyeR = eye[1],
        .brows = e->brows, .mouth = fv.mouth_now ? fv.mouth_now : e->mouth,
        .face = fv.blush_face ? fv.blush_face : "calm", .face_opa = (uint8_t) lroundf(fv.blush * 255.f),
        .under = fv.under_face, .under_opa = (uint8_t) lroundf(fv.under * 255.f),
        .brow_dx = {fv.brow_off[0][0], fv.brow_off[1][0]}, .brow_dy = {fv.brow_off[0][1], fv.brow_off[1][1]},
        .gaze_x = fv.look[0], .gaze_y = fv.look[1], .turn_x = fv.look[2], .turn_y = fv.look[3],
        .sway_x = fv.sway_px,
        .iris_dx = {fv.iris_off[0][0], fv.iris_off[1][0]}, .iris_dy = {fv.iris_off[0][1], fv.iris_off[1][1]},
        .dip_down = lid ? anim.dip_down : 0, .dip_in = lid ? anim.dip_in : 0,   // under her lids, back when they open
        .outfit = wr.n ? wr.worn[WEAR_OUTFIT] : NULL,
        .outfit_from = wr.changing && wr.change_kind == WEAR_OUTFIT ? wr.from : NULL,
        .accessory = wr.worn[WEAR_ACCESSORY][0] ? wr.worn[WEAR_ACCESSORY] : NULL,
        .accessory_from = wr.changing && wr.change_kind == WEAR_ACCESSORY && wr.from[0] ? wr.from : NULL,
        .look = wr.worn[WEAR_MAKEUP][0] ? wr.worn[WEAR_MAKEUP] : NULL,
        .look_from = wr.changing && wr.change_kind == WEAR_MAKEUP && wr.from[0] ? wr.from : NULL,
        .changing = wr.changing ? (uint8_t) (wr.change_kind + 1) : 0,
        .wear_new = wr.changing ? wr.wear_new : 255, .wear_old = wr.changing ? wr.wear_old : 0,
    };
    // All of her is composed whole, also under her bubble or a card: the move's picture shows what they cover, and
    // after a turn of the screen they are elsewhere. Not under a page that covers all of her
    lv_area_t skip[PLANE_COUNT], done[DONE_MAX];
    const int skip_n = all && !planes_cover_all() ? 0 : planes_covered(skip);
    const int n = face_layers_show(&st, all, skip, skip_n, done, DONE_MAX);
    wr.composed++;
    for (int i = 0; i < n; i++) {
        lv_obj_invalidate_area(fv.base, &done[i]);
    }
}


// A plane over her has gone from an area: she is composed there, at the next pass of the screen's task, when what
// replaces it (a page after the menu) covers what it covers
static lv_area_t to_reveal = {0, 0, -1, -1};

static void reveal(void *arg) {
    (void) arg;
    const lv_area_t area = to_reveal;
    to_reveal = (lv_area_t) {0, 0, -1, -1};
    if (!fv.ready || fv.moving) {
        return;                             // the move composes her whole when it ends
    }
    lv_area_t skip[PLANE_COUNT], done[DONE_MAX];
    const int n = face_layers_reveal(&area, skip, planes_covered(skip), done, DONE_MAX);
    for (int i = 0; i < n; i++) {
        lv_obj_invalidate_area(fv.base, &done[i]);
    }
}

static void uncovered(const lv_area_t *area) {
    const bool scheduled = to_reveal.x2 >= to_reveal.x1;
    if (scheduled) {
        to_reveal = (lv_area_t) {LV_MIN(to_reveal.x1, area->x1), LV_MIN(to_reveal.y1, area->y1),
                                 LV_MAX(to_reveal.x2, area->x2), LV_MAX(to_reveal.y2, area->y2)};
    } else {
        to_reveal = *area;
        lv_async_call(reveal, NULL);
    }
}


// Her bubble covers her but for its rounded corners
static void bubble_covers(bool shown) {
    const orientation_t *o = fv.orient;
    const lv_area_t inner = {o->bubble_x + 6, o->bubble_y + 6, o->bubble_x + o->bubble_w - 7,
                             o->bubble_y + o->bubble_h - 7};
    planes_cover(PLANE_BUBBLE, shown ? &inner : NULL);
}


static void layers_rest(void) {
    const expression_t *e = fv.shown;
    const look_t *look = NULL;
    for (size_t i = 0; e->gaze && fv.gaze != NULL && i < anim.looks_n; i++) {
        if (strcmp(anim.looks[i].name, fv.gaze) == 0) {
            look = &anim.looks[i];
        }
    }
    fv.look_to[0] = look ? look->gaze_x : 0;
    fv.look_to[1] = look ? look->gaze_y : 0;
    fv.look_to[2] = look ? look->turn_x : e->turn_x;
    fv.look_to[3] = look ? look->turn_y : e->turn_y;
    layers_show(false);
}


static float clampf(float v, float m) {
    return v > m ? m : v < -m ? -m : v;
}


// One step of her bangs' spring toward where the motion pushes them
static void hair_step(float dt) {
    const float a = fabsf(motion_ax) < MOTION_DEADBAND ? 0 : motion_ax;
    const float to = clampf(-HAIR_PX_PER_MS2 * a + HAIR_HANG_PX * motion_hang, HAIR_MAX_PX);
    const float w = 2.f * (float) M_PI * HAIR_HZ;
    fv.hair_v += (w * w * (to - fv.hair) - 2.f * HAIR_DAMPING * w * fv.hair_v) * dt;
    fv.hair += fv.hair_v * dt;
    if (fabsf(fv.hair - to) < .05f && fabsf(fv.hair_v) < .5f) {
        fv.hair = to;
        fv.hair_v = 0;
    }
}


static void layers_tick(uint32_t now) {
    bool changed = false;
    const float dt = fminf((float) (now - fv.spring_ms) / 1000.f, .05f);
    fv.spring_ms = now;
    if (dt > 0) {
        hair_step(dt);
        // Drawn again once they are most of a pixel from where they are drawn: at rest near half a pixel, the motion
        // sensor's noise would swing them a pixel back and forth, and each swing composes most of her
        if (fabsf(fv.hair - fv.sway_px) >= HAIR_REDRAW_PX) {
            fv.sway_px = (int16_t) lroundf(fv.hair);
            changed = true;
        }
    }
    if (fv.blink_step < fv.blink_steps && (int32_t) (now - fv.blink_until) >= 0) {
        fv.blink_step++;
        fv.blink_until = now + (fv.blink_step < fv.blink_steps ? fv.blink_seq[fv.blink_step].ms : 0);
        changed = true;
    }
    for (int i = 0; i < 4; i++) {
        const float d = fv.look_to[i] - fv.look[i];
        if (d != 0) {
            fv.look[i] = fabsf(d) < .01f ? fv.look_to[i] : fv.look[i] + d * anim.ease;
            changed = true;
        }
    }
    if ((fv.pass[0] || fv.pass[1]) && (int32_t) (now - fv.pass_until) >= 0) {
        fv.pass[0] = fv.pass[1] = false;
        changed = true;
    }
    // Her blush comes and goes; while it goes, its skin is still the one fading. One blush changing to another fades
    // in as the one before fades out (each skin is only what differs from her calm one)
    const bool blushing = fv.shown != NULL && strcmp(fv.shown->face, "calm") != 0;
    if (blushing && (fv.blush_face == NULL || strcmp(fv.blush_face, fv.shown->face) != 0)) {
        if (fv.blush_face != NULL && fv.blush > 0 && fv.blush >= fv.under) {
            fv.under_face = fv.blush_face;      // what shows most fades out
            fv.under = fv.blush;
        }
        fv.blush_face = fv.shown->face;
        fv.blush = 0;
        changed = true;
    }
    const float blush_to = blushing ? 1.f : 0.f;
    if (dt > 0 && (fv.blush != blush_to || fv.under > 0)) {
        const float step = dt / anim.blush_s;
        fv.blush = fabsf(blush_to - fv.blush) <= step ? blush_to : fv.blush + (blush_to > fv.blush ? step : -step);
        fv.under = fv.under <= step ? 0 : fv.under - step;
        if (fv.under == 0) {
            fv.under_face = NULL;
        }
        changed = true;
    }
    if (wear_step(now)) {
        changed = true;
    }
    float *offsets[] = {fv.iris_off[0], fv.iris_off[1], fv.brow_off[0], fv.brow_off[1]};
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 2; j++) {
            float *o = &offsets[i][j];
            if (*o != 0) {
                *o = fabsf(*o) < .3f ? 0 : *o * (1.f - anim.ease);
                changed = true;
            }
        }
    }
    if (changed) {
        layers_show(false);
    }
    if ((int32_t) (now - fv.next_layers_stats) >= 0) {
        fv.next_layers_stats = now + LAYERS_STATS_MS;
        uint32_t frames, mean_us, max_us, area;
        face_layers_take_stats(&frames, &mean_us, &max_us, &area);
        if (frames > 0) {
            ESP_LOGI("FaceLayers", "{\"frames\":%lu,\"compose_mean_ms\":%.1f,\"compose_max_ms\":%.1f,\"area_pct\":%lu}",
                     (unsigned long) frames, mean_us / 1000.f, max_us / 1000.f, (unsigned long) area);
        }
    }
}


// ---- Rest states: the expression shown, and where she looks when it lets her --------------------------------

// Every change of her eyes and mouth is a cut, as in drawn animation: a cross-fade between two drawings shows both at
// once (two sets of lids, two mouths)
static void apply_rest(void) {
    if (!fv.typing) {
        fv.mouth_now = NULL;
    }
    layers_rest();
}


// When her expression changes: what moves on a face moves, what changes shape cuts. Each new iris
// and brow starts where the old one was on the screen and glides to its own place, as her gaze does. An eye that opens
// or shuts passes through her half-shut lids, as in a blink. Her eyes as wholes, her lids' shapes and her mouth cut
static void move_parts(const expression_t *from, const expression_t *to) {
    const char *old[2] = {from->eyeL, from->eyeR}, *now[2] = {to->eyeL, to->eyeR};
    const char *side[2] = {"L", "R"};
    for (int i = 0; i < 2; i++) {
        float ox, oy, nx, ny;
        char a[32], b[32];
        if (strcmp(from->brows, to->brows) != 0) {
            snprintf(a, sizeof(a), "brow_%s_%s", from->brows, side[i]);
            snprintf(b, sizeof(b), "brow_%s_%s", to->brows, side[i]);
            if (face_layers_centre(a, &ox, &oy) && face_layers_centre(b, &nx, &ny)) {
                fv.brow_off[i][0] += ox - nx;
                fv.brow_off[i][1] += oy - ny;
            }
        }
        if (strcmp(old[i], now[i]) == 0) {
            continue;
        }
        const bool was_open = face_layers_iris(old[i], i, &ox, &oy), open = face_layers_iris(now[i], i, &nx, &ny);
        if (was_open && open) {
            fv.iris_off[i][0] += ox - nx;
            fv.iris_off[i][1] += oy - ny;
        } else {
            fv.iris_off[i][0] = fv.iris_off[i][1] = 0;
        }
        float hx, hy;
        if (was_open != open && face_layers_iris(anim.pass_lid, i, &hx, &hy)) {
            fv.pass[i] = true;
            fv.pass_until = lv_tick_get() + anim.pass_ms;
        }
    }
}


static void show_expression(const expression_t *e) {
    if (fv.shown != NULL) {
        move_parts(fv.shown, e);
    }
    fv.shown = e;
    fv.blink_steps = 0;        // stop a blink under way
    apply_rest();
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
    layers_show(!held);
}


static void start_typing(void) {
    lv_label_set_text(fv.label, "");
    lv_obj_set_y(fv.label, 0);
    lv_obj_set_hidden(fv.bubble, false);
    bubble_covers(true);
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
        layers_show(false);
        face_layers_reveal(&whole, NULL, 0, done, DONE_MAX);
    } else {
        face_layers_open(o->talk->name, layers_frame, o->w, o->h);
        layers_show(true);
    }
    lv_image_set_src(fv.move, &layers_dsc);
    fv.moving = true;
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
        if ((int32_t) (now - fv.next_mouth_ms) >= 0) {
            fv.mouth_now = anim.talk[face_random() % anim.talk_n];   // NULL: her expression's own mouth
            layers_show(false);
            fv.next_mouth_ms = now + rand_between(anim.talk_every[0], anim.talk_every[1]);
        }
        if (fv.typed >= fv.text_len) {
            fv.typing = false;
            fv.mouth_now = NULL;
            layers_show(false);
            uint32_t linger = LINGER_MS + LINGER_PER_CHAR_MS * (uint32_t) fv.text_len;
            fv.bubble_until = now + (linger < LINGER_MAX_MS ? linger : LINGER_MAX_MS);
        }
    } else if (fv.bubble_shown && (int32_t) (now - fv.bubble_until) >= 0) {
        fv.bubble_shown = false;
        if (fv.emotion_until != 0 && (int32_t) (now + EMOTION_MS - fv.emotion_until) > 0) {
            fv.emotion_until = now + EMOTION_MS;
        }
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


// ---- Her own life: blinking, glancing, the demo ---------------------------------------------------------------

static void blink(void) {
    const bool twice = anim.double_in > 0 && face_random() % anim.double_in == 0 && anim.twice_n > 0;
    fv.blink_seq = twice ? anim.twice : anim.once;
    fv.blink_step = 0;
    fv.blink_steps = twice ? anim.twice_n : anim.once_n;
    fv.blink_until = lv_tick_get() + fv.blink_seq[0].ms;
    layers_show(false);
}


static void demo_tick(uint32_t now) {
    if (!fv.demo || (int32_t) (now - fv.next_demo) < 0 || fv.typing || fv.bubble_shown || fv.moving) {
        return;
    }
    fv.demo_at++;
    if (fv.demo_at % 4 == 0) {
        say(DEMO_LINES[(fv.demo_at / 4) % (sizeof(DEMO_LINES) / sizeof(DEMO_LINES[0]))]);
    } else {
        fv.expr = &fv.exprs[fv.demo_at % fv.expr_count];
        fv.emotion_until = now + EMOTION_MS;
        show_expression(fv.expr);
    }
    fv.next_demo = now + 3500;
}


static const moment_t *moment_of(const expression_t *e) {
    for (size_t i = 0; i < anim.moments_n; i++) {
        if (strcmp(anim.moments[i].name, e->name) == 0) {
            return &anim.moments[i];
        }
    }
    return NULL;
}


// The face `e` settles into if it is a moment, else `e`; NULL if a moment settles back to what was before it
static const expression_t *settled(const expression_t *e) {
    const moment_t *m = moment_of(e);
    return m == NULL ? e : m->settle != NULL ? find_expression(m->settle) : NULL;
}


// A face she can rest on: a moment's settled face, or neutral when it has none
static const expression_t *holdable(const expression_t *e) {
    const expression_t *h = settled(e);
    return h != NULL ? h : &fv.exprs[0];
}


// Show an emotion: one she can hold lasts as an emotion; a moment shows for its time, then its settled face is the
// emotion (or, with none, what she showed before stays)
static void begin_emotion(const expression_t *e, uint32_t now) {
    const moment_t *m = moment_of(e);
    const expression_t *keep = settled(e);
    if (keep != NULL) {
        fv.expr = keep;
        fv.emotion_until = now + EMOTION_MS;
    }
    show_expression(e);
    fv.react_until = m != NULL ? now + m->ms : 0;
}


static void take_snapshot(void);

static void tick_cb(lv_timer_t *t) {
    (void) t;
    const uint32_t now = lv_tick_get();
    take_snapshot();
    if (fv.taps.n > 0 && now - fv.taps.last >= TAPS_GAP_MS) {
        tell_taps();
    }
    if (!fv.ready || asleep) {
        return;
    }
    if (fv.moving && planes_cover_all()) {
        lv_anim_delete(&fv.move_anim, move_exec);   // covered part way: the move ends now
        move_done(NULL);
    }

    if (fv.react_until != 0 && (int32_t) (now - fv.react_until) >= 0) {
        fv.react_until = 0;
        show_expression(fv.expr);
    }
    // An emotion fades back to her mood, once she has finished speaking
    if (fv.emotion_until != 0 && !fv.typing && !fv.bubble_shown && (int32_t) (now - fv.emotion_until) >= 0) {
        fv.emotion_until = 0;
        fv.expr = fv.mood;
        if (fv.react_until == 0) {
            show_expression(fv.expr);
        }
    }

    // Where she looks: told, at a touch, or around by herself now and then
    if (fv.gaze_held && (int32_t) (now - fv.gaze_until) >= 0) {
        fv.gaze_held = false;
        fv.gaze = NULL;
        fv.next_glance = now + rand_between(anim.glance_after[0], anim.glance_after[1]);
        apply_rest();
    } else if (!fv.gaze_held && (int32_t) (now - fv.next_glance) >= 0) {
        fv.gaze = fv.gaze == NULL && anim.looks_n > 0 ? anim.looks[face_random() % anim.looks_n].name : NULL;
        fv.next_glance = now + (fv.gaze ? rand_between(anim.glance_look[0], anim.glance_look[1])
                                        : rand_between(anim.glance_rest[0], anim.glance_rest[1]));
        apply_rest();
    }

    // Blinking, unless her eyes are shut already (an eye is open where her pack has its iris)
    if ((int32_t) (now - fv.next_blink) >= 0) {
        fv.next_blink = now + rand_between(anim.blink_every[0], anim.blink_every[1]);
        float x, y;
        if (!fv.moving && (face_layers_iris(fv.shown->eyeL, 0, &x, &y) || face_layers_iris(fv.shown->eyeR, 1, &x, &y))) {
            blink();
        }
    }

    layers_tick(now);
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
    face_layers_close();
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
    face_layers_close();        // composed anew: her state starts again, and the frame may be another orientation's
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
    anim = ANIMATION;
    fv.expr_count = load_layered_expressions();
    load_animation();
    fv.exprs = layered_expressions;
    if (fv.expr_count == 0) {
        show_message("The face in flash has no expressions.");
        return;
    }
    layers_dsc = (lv_image_dsc_t) {
        .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = o->w, .h = o->h,
                   .stride = (uint32_t) o->w * 2},
        .data_size = (uint32_t) o->w * o->h * 2,
        .data = (const uint8_t *) layers_frame,
    };

    fv.base = image(screen);
    lv_image_set_src(fv.base, &layers_dsc);
    fv.move = image(screen);
    lv_image_set_pivot(fv.move, o->w / 2, o->h / 2);
    lv_image_set_antialias(fv.move, false);   // nearest pixel while she moves: smoothing the scale took most of a frame
    lv_obj_set_hidden(fv.move, true);

    fv.mood = fv.expr = fv.shown = &fv.exprs[0];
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

    const uint32_t now = lv_tick_get();
    fv.next_blink = now + 1500;
    fv.next_glance = now + 3000;
    fv.ready = true;
    fv.timer = lv_timer_create(tick_cb, TICK_MS, NULL);
    ESP_LOGI(TAG, "Her face is up, %s (%d degrees)", o == &LANDSCAPE ? "landscape" : "portrait", deg);
}


// Her face on its own object filling the screen: building her again (a turn of the screen) clears only it, and what
// is drawn over her (the power button's menu, the settings) stays
void face_view_create(lv_obj_t *screen) {
    lv_obj_t *host = lv_obj_create(screen);
    lv_obj_remove_style_all(host);
    lv_obj_set_size(host, lv_pct(100), lv_pct(100));
    lv_obj_set_clickable(host, true);   // her touches
    planes_on_uncover(uncovered);
    build(host, load_rotation());
}


// ---- What other tasks ask of her face: each a command, run on the screen's task (screen.h, ADR-010). A function
// checks what it is given and returns at once; the change happens there within 10 ms ----

#define NAME_MAX_LEN 24

static void do_express(void *arg) {
    const expression_t *e = find_expression(arg);
    if (e != NULL && fv.ready) {
        begin_emotion(e, lv_tick_get());
        rtt_applied(strcmp(arg, "thinking") == 0 ? RTT_THINK : RTT_FACE);
    }
}

bool face_view_express(const char *name) {
    char n[NAME_MAX_LEN];
    if (find_expression(name) == NULL || snprintf(n, sizeof n, "%s", name) >= (int) sizeof n) {
        return false;
    }
    return screen_run(do_express, n, sizeof n);
}


typedef struct {
    uint8_t kind;
    char name[ITEM_LEN];
} wear_arg_t;

// Put on an item of her wardrobe ("none": none of its kind), over what she wore, fading over the animation's wear
// ms; a change under way ends at once. Dark, she changes at once: nothing is drawn
static void do_wear(void *arg) {
    const wear_arg_t *a = arg;
    const char *name = a->name;
    const bool none = strcmp(name, "none") == 0;
    if (!fv.ready || (!none && find_item(name) == NULL)) {
        if (!none) {
            face_pack_unwear(name);                     // not put on: what face_view_wear took is let go
        }
        return;
    }
    char *slot = wr.worn[a->kind];
    if (strcmp(slot, none ? "" : name) == 0) {
        if (!none) {
            face_pack_unwear(name);                     // worn already: what face_view_wear took is let go
        }
        return;
    }
    wear_done();
    snprintf(wr.from, sizeof wr.from, "%s", slot);
    snprintf(slot, ITEM_LEN, "%s", none ? "" : name);
    wr.change_kind = a->kind;
    wr.changing = true;
    wr.change_at = lv_tick_get();
    wr.wear_new = 0;
    wr.wear_old = 255;
    if (asleep) {
        wear_done();
    }
    layers_show(false);
    ESP_LOGI(TAG, "{\"wears\":\"%s\",\"accessory\":\"%s\",\"makeup\":\"%s\"}", wr.worn[WEAR_OUTFIT],
             wr.worn[WEAR_ACCESSORY], wr.worn[WEAR_MAKEUP]);
}

static const char *words_of(const char *name) {
    const wear_item_t *it = find_item(name);
    return it != NULL ? it->words : name;
}

// A change in her feed (ADR-013), said as hers when she made it (quiet: she knows), else as who made it
static void say_change(wear_kind_t kind, const char *item, const char *before, const char *by) {
    const bool self = by != NULL && strcmp(by, "you") == 0;
    const char *who = by != NULL && by[0] ? by : "someone on your settings page";
    const bool off = strcmp(item, "none") == 0;
    char what[160];
    if (kind == WEAR_OUTFIT) {
        snprintf(what, sizeof what, self ? "you changed into %s%s" : "%s changed you into %s", self ? words_of(item) : who,
                 self ? "" : words_of(item));
    } else if (!off) {
        snprintf(what, sizeof what, self ? "you put on %s%s" : "%s put %s on you", self ? words_of(item) : who,
                 self ? "" : words_of(item));
    } else {
        snprintf(what, sizeof what, self ? "you took off %s%s" : "%s took %s off you", self ? words_of(before) : who,
                 self ? "" : words_of(before));
    }
    if (self) {
        events_add_quiet("%s", what);
    } else {
        events_add("%s", what);
    }
}

bool face_view_wear(wear_kind_t kind, const char *item, const char *by, char *err, size_t err_size) {
    wear_arg_t n = {.kind = (uint8_t) kind};
    const bool none = strcmp(item, "none") == 0;
    const wear_item_t *it = none ? NULL : find_item(item);
    if (wr.n == 0) {
        snprintf(err, err_size, "her face has no wardrobe");
        return false;
    }
    if (none ? kind == WEAR_OUTFIT : it == NULL || it->kind != kind) {
        snprintf(err, err_size, "not in her wardrobe (GET /wardrobe lists it)");
        return false;
    }
    if (!none) {
        const esp_err_t e = face_pack_wear(item, WEAR_PSRAM_LEFT);     // its images out of flash, before she shows it
        if (e != ESP_OK) {
            snprintf(err, err_size, e == ESP_ERR_NO_MEM ? "no room in memory to put it on" : "could not read it");
            return false;
        }
    }
    snprintf(n.name, sizeof n.name, "%s", item);
    if (!screen_run(do_wear, &n, sizeof n)) {
        if (!none) {
            face_pack_unwear(item);
        }
        snprintf(err, err_size, "her screen is busy");
        return false;
    }
    char *chosen = wr.chosen[kind], before[ITEM_LEN];
    snprintf(before, sizeof before, "%s", chosen);
    snprintf(chosen, ITEM_LEN, "%s", none ? "" : item);
    if (strcmp(before, chosen) != 0) {
        say_change(kind, item, before, by);
    }
    nvs_handle_t h;
    if (nvs_open(WARDROBE_NVS, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, wr.key[kind], chosen);
        nvs_commit(h);
        nvs_close(h);
    }
    return true;
}

size_t face_view_wardrobe_text(char *out, size_t size) {
    size_t at = 0;
    out[0] = '\0';
    for (int i = 0; i < wr.n && at < size; i++) {
        at += snprintf(out + at, size - at, "%s\t%s\t%s\n", KIND_NAME[wr.items[i].kind], wr.items[i].name,
                       wr.items[i].words);
    }
    return at < size ? at : size - 1;
}

void face_view_worn_words(char *out, size_t size) {
    const char *acc = wr.chosen[WEAR_ACCESSORY], *look = wr.chosen[WEAR_MAKEUP];
    snprintf(out, size, "%s; %s; %s", words_of(wr.chosen[WEAR_OUTFIT]), acc[0] ? words_of(acc) : "nothing in your hair",
             look[0] ? words_of(look) : "no makeup");
}

bool face_view_worn(wear_kind_t kind, char *out, size_t size) {
    snprintf(out, size, "%s", wr.chosen[kind]);
    return wr.n > 0;
}

int face_view_wardrobe_items(wear_kind_t kind, char *out, size_t size) {
    // NUL-separated names ending with "", as a setting's choices; but for an outfit "none" first
    size_t at = 0;
    int n = 0;
    if (kind != WEAR_OUTFIT && size > 5) {
        memcpy(out, "none", 5);
        at = 5;
        n = 1;
    }
    for (int i = 0; i < wr.n; i++) {
        const size_t len = strlen(wr.items[i].name) + 1;
        if (wr.items[i].kind == kind && at + len < size) {
            memcpy(out + at, wr.items[i].name, len);
            at += len;
            n++;
        }
    }
    if (at < size) {
        out[at] = '\0';
    }
    return n;
}

size_t face_view_wardrobe(char *buf, size_t size) {
    // Read on another task: the list is written once at start, before any task asks; what she wears may be a change
    // behind
    size_t at = snprintf(buf, size, "{\"wears\":\"%s\",\"accessory\":\"%s\",\"makeup\":\"%s\",\"items\":[",
                         wr.chosen[WEAR_OUTFIT], wr.chosen[WEAR_ACCESSORY], wr.chosen[WEAR_MAKEUP]);
    for (int i = 0; i < wr.n && at < size; i++) {
        at += snprintf(buf + at, size - at, "%s{\"name\":\"%s\",\"kind\":\"%s\",\"own\":%s,\"what\":\"%s\"}",
                       i ? "," : "", wr.items[i].name, KIND_NAME[wr.items[i].kind],
                       strcmp(wr.items[i].name, wr.own) == 0 ? "true" : "false", wr.items[i].words);
    }
    if (at < size) {
        at += snprintf(buf + at, size - at, "]}");
    }
    return at < size ? at : size - 1;
}


static void do_mood(void *arg) {
    const expression_t *e = find_expression(arg);
    if (e == NULL || !fv.ready) {
        return;
    }
    e = holdable(e);
    const bool changed = fv.mood != e;
    fv.mood = e;
    if (fv.emotion_until == 0 && changed) {
        fv.expr = e;
        if (fv.react_until == 0) {
            show_expression(e);
        }
    }
}

bool face_view_mood(const char *name) {
    char n[NAME_MAX_LEN];
    if (find_expression(name) == NULL || snprintf(n, sizeof n, "%s", name) >= (int) sizeof n) {
        return false;
    }
    return screen_run(do_mood, n, sizeof n);
}


static void do_settle(void *arg) {
    (void) arg;
    if (!fv.ready) {
        return;
    }
    fv.emotion_until = 0;
    if (fv.expr != fv.mood) {
        fv.expr = fv.mood;
        if (fv.react_until == 0) {
            show_expression(fv.expr);
        }
    }
}

void face_view_settle(void) {
    screen_run(do_settle, NULL, 0);
}


void face_view_motion(float ax, float hang) {
    if (fixed_rng != 0) {
        return;                    // a recording made again: her bangs hang straight, as no motion repeats
    }
    motion_ax = ax;
    motion_hang = hang;
}


static void do_nudge(void *arg) {
    if (fv.ready) {
        fv.hair_v += *(float *) arg;
    }
}

void face_view_nudge(float vx) {
    screen_run(do_nudge, &vx, sizeof vx);
}


void face_view_set_dark(bool dark) {
    asleep = dark;
}

bool face_view_showing(void) {
    return fv.typing || fv.bubble_shown || fv.demo;
}

static void do_bright(void *arg) {
    (void) arg;
    if (!asleep) {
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


typedef struct {
    char direction[NAME_MAX_LEN];   // empty: at you
    uint32_t hold_ms;
} look_ask_t;

static const char *look_named(const char *direction) {
    for (size_t i = 0; i < anim.looks_n; i++) {
        if (strcmp(direction, anim.looks[i].name) == 0) {
            return anim.looks[i].name;
        }
    }
    return NULL;
}

static void do_look(void *arg) {
    const look_ask_t *l = arg;
    const char *gaze = l->direction[0] ? look_named(l->direction) : NULL;
    if (!fv.ready || (l->direction[0] && gaze == NULL)) {
        return;
    }
    fv.gaze = gaze;
    fv.gaze_held = true;
    fv.gaze_until = lv_tick_get() + l->hold_ms;
    apply_rest();
}

bool face_view_look(const char *direction, uint32_t hold_ms) {
    look_ask_t l = {.hold_ms = hold_ms};
    const bool centre = strcmp(direction, "centre") == 0 || strcmp(direction, "center") == 0;
    if (!centre) {
        if (look_named(direction) == NULL || snprintf(l.direction, sizeof l.direction, "%s", direction) >=
                                                     (int) sizeof l.direction) {
            return false;
        }
    }
    return screen_run(do_look, &l, sizeof l);
}


static void do_fix(void *arg) {
    const uint32_t seed = *(uint32_t *) arg;
    if (!fv.ready) {
        return;
    }
    fixed_rng = seed;
    if (seed != 0) {
        // From rest: her first expression, at you, nothing under way; her blink and glance clocks from the seed
        const uint32_t now = lv_tick_get();
        fv.shown = fv.expr = fv.mood = &fv.exprs[0];
        fv.react_until = fv.emotion_until = 0;
        fv.gaze = NULL;
        fv.gaze_held = false;
        memset(fv.look, 0, sizeof(fv.look));
        memset(fv.look_to, 0, sizeof(fv.look_to));
        memset(fv.iris_off, 0, sizeof(fv.iris_off));
        memset(fv.brow_off, 0, sizeof(fv.brow_off));
        fv.pass[0] = fv.pass[1] = false;
        fv.blush = 0;
        fv.blush_face = NULL;
        fv.under = 0;
        fv.under_face = NULL;
        fv.blink_steps = 0;
        fv.hair = fv.hair_v = 0;
        fv.sway_px = 0;
        motion_ax = motion_hang = 0;
        fv.spring_ms = now;
        fv.next_blink = now + rand_between(anim.blink_every[0], anim.blink_every[1]);
        fv.next_glance = now + rand_between(anim.glance_rest[0], anim.glance_rest[1]);
        layers_show(true);
    }
}

void face_view_fix(uint32_t seed) {
    screen_run(do_fix, &seed, sizeof seed);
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


// Her state for other tasks, copied by the screen's task at each tick of her clock
typedef struct {
    bool face, asleep, landscape, moving, typing, bubble, demo;
    char mood[NAME_MAX_LEN], expr[NAME_MAX_LEN], shown[NAME_MAX_LEN], gaze[NAME_MAX_LEN], layout[NAME_MAX_LEN];
    char outfit[ITEM_LEN], accessory[ITEM_LEN], makeup[ITEM_LEN];
} snapshot_t;

static snapshot_t snap;
static portMUX_TYPE snap_lock = portMUX_INITIALIZER_UNLOCKED;

static void take_snapshot(void) {
    snapshot_t s = {.face = fv.ready};
    if (fv.ready) {
        s.asleep = asleep;
        s.landscape = fv.orient == &LANDSCAPE;
        s.moving = fv.moving;
        s.typing = fv.typing;
        s.bubble = fv.bubble_shown;
        s.demo = fv.demo;
        snprintf(s.mood, sizeof s.mood, "%s", fv.mood->name);
        snprintf(s.expr, sizeof s.expr, "%s", fv.expr->name);
        snprintf(s.shown, sizeof s.shown, "%s", fv.shown->name);
        snprintf(s.gaze, sizeof s.gaze, "%s", fv.gaze ? fv.gaze : "centre");
        snprintf(s.layout, sizeof s.layout, "%s", fv.layout->name);
        snprintf(s.outfit, sizeof s.outfit, "%s", wr.worn[WEAR_OUTFIT]);
        snprintf(s.accessory, sizeof s.accessory, "%s", wr.worn[WEAR_ACCESSORY]);
        snprintf(s.makeup, sizeof s.makeup, "%s", wr.worn[WEAR_MAKEUP]);
    }
    taskENTER_CRITICAL(&snap_lock);
    snap = s;
    taskEXIT_CRITICAL(&snap_lock);
}

size_t face_view_status(char *buf, size_t size) {
    taskENTER_CRITICAL(&snap_lock);
    const snapshot_t s = snap;
    taskEXIT_CRITICAL(&snap_lock);
    if (!s.face) {
        return snprintf(buf, size, "{\"face\":false}");
    }
    const size_t n = snprintf(buf, size,
                     "{\"face\":true,\"asleep\":%s,\"orientation\":\"%s\",\"mood\":\"%s\",\"expression\":\"%s\",\"shown\":\"%s\",\"gaze\":\"%s\",\"layout\":\"%s\","
                     "\"moving\":%s,\"talking\":%s,\"bubble\":%s,\"demo\":%s,\"wears\":\"%s\",\"accessory\":\"%s\",\"makeup\":\"%s\"}",
                     s.asleep ? "true" : "false", s.landscape ? "landscape" : "portrait", s.mood, s.expr, s.shown, s.gaze, s.layout,
                     s.moving ? "true" : "false", s.typing ? "true" : "false", s.bubble ? "true" : "false",
                     s.demo ? "true" : "false", s.outfit, s.accessory, s.makeup);
    return n < size ? n : size - 1;
}
