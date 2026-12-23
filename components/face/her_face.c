#include "her_face.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "events.h"
#include "face_layers.h"
#include "face_pack.h"
#include "freertos/FreeRTOS.h"
#include "nvs.h"
#include "planes.h"
#include "screen.h"

#define TAG "HerFace"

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

// Her body (ADR-004), kept when she is built again: the motion her body service last felt, in the screen's frame
// (across, m/s² without gravity; hang: gravity's share across), and whether she sleeps
static volatile float motion_ax, motion_hang;
static volatile bool asleep;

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

static struct {
    bool ready;
    bool held;                      // she is drawn another way for now (her_face_hold): nothing is composed
    bool talking;                   // her mouth talks
    lv_obj_t *picture;              // the image that shows the frame she is composed into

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
    uint32_t next_mouth_ms;
} hf;

static void (*on_shown)(const char *name);


// Her random choices (blinks, glances, talking mouths): the chip's, or a fixed sequence from a seed while her clock is
// stopped for recording (her_face_fix), so a recording can be made again, here or on the computer (animate.py)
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
    for (size_t i = 0; i < hf.expr_count; i++) {
        if (strcmp(hf.exprs[i].name, name) == 0) {
            return &hf.exprs[i];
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
// they are done at start (face_view_start) and by the settings' task (her_face_wear); the screen's task only
// shows the change, and lets an item go (each worn state holds one face_pack_wear of its items)

#define WARDROBE_MAX 16
#define ITEM_LEN 24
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

void her_face_dress(void) {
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
    for (int i = 0; i < RELEASE_MAX && !hf.held; i++) {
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

// What covers her now, in her frame's own pixels
static int over_frame(lv_area_t *skip) {
    lv_area_t at;
    lv_obj_get_coords(hf.picture, &at);
    const int n = planes_covered(skip);
    for (int i = 0; i < n; i++) {
        lv_area_move(&skip[i], -at.x1, -at.y1);
    }
    return n;
}

static void redraw(lv_area_t *done, int n) {
    if (face_layers_shown_already()) {
        return;
    }
    lv_area_t at;
    lv_obj_get_coords(hf.picture, &at);
    for (int i = 0; i < n; i++) {
        lv_area_move(&done[i], at.x1, at.y1);
        lv_obj_invalidate_area(hf.picture, &done[i]);
    }
}

static void layers_show(bool all) {
    if (hf.held) {
        return;                             // the move draws itself
    }
    const expression_t *e = hf.shown;
    const char *lid = hf.blink_step < hf.blink_steps ? hf.blink_seq[hf.blink_step].lid : NULL;
    const char *eye[2] = {e->eyeL, e->eyeR};
    for (int i = 0; i < 2; i++) {
        float x, y;
        if (lid != NULL && face_layers_iris(eye[i], i, &x, &y)) {
            eye[i] = lid;                   // a blink shuts an open eye; one shut already (a wink) stays as it is
        } else if (hf.pass[i]) {
            eye[i] = anim.pass_lid;
        }
    }
    const face_layers_state_t st = {
        .eyeL = eye[0], .eyeR = eye[1],
        .brows = e->brows, .mouth = hf.mouth_now ? hf.mouth_now : e->mouth,
        .face = hf.blush_face ? hf.blush_face : "calm", .face_opa = (uint8_t) lroundf(hf.blush * 255.f),
        .under = hf.under_face, .under_opa = (uint8_t) lroundf(hf.under * 255.f),
        .brow_dx = {hf.brow_off[0][0], hf.brow_off[1][0]}, .brow_dy = {hf.brow_off[0][1], hf.brow_off[1][1]},
        .gaze_x = hf.look[0], .gaze_y = hf.look[1], .turn_x = hf.look[2], .turn_y = hf.look[3],
        .sway_x = hf.sway_px,
        .iris_dx = {hf.iris_off[0][0], hf.iris_off[1][0]}, .iris_dy = {hf.iris_off[0][1], hf.iris_off[1][1]},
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
    // All of her is composed whole, also under what covers part of her: a move's picture shows that too, and after a
    // turn of the screen it is elsewhere. Not under a page that covers all of her
    lv_area_t skip[PLANES_MAX], done[DONE_MAX];
    const int skip_n = all && !planes_cover_all() ? 0 : over_frame(skip);
    const int n = face_layers_show(&st, all, skip, skip_n, done, DONE_MAX);
    wr.composed++;
    redraw(done, n);
}


// A plane over her has gone from an area: she is composed there, at the next pass of the screen's task, when what
// replaces it (a page after the menu) covers what it covers
static lv_area_t to_reveal = {0, 0, -1, -1};

static void reveal(void *arg) {
    (void) arg;
    lv_area_t area = to_reveal;
    to_reveal = (lv_area_t) {0, 0, -1, -1};
    if (!hf.ready || hf.held) {
        return;                             // the move composes her whole when it ends
    }
    lv_area_t at, skip[PLANES_MAX], done[DONE_MAX];
    lv_obj_get_coords(hf.picture, &at);
    lv_area_move(&area, -at.x1, -at.y1);
    redraw(done, face_layers_reveal(&area, skip, over_frame(skip), done, DONE_MAX));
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


static void layers_rest(void) {
    const expression_t *e = hf.shown;
    const look_t *look = NULL;
    for (size_t i = 0; e->gaze && hf.gaze != NULL && i < anim.looks_n; i++) {
        if (strcmp(anim.looks[i].name, hf.gaze) == 0) {
            look = &anim.looks[i];
        }
    }
    hf.look_to[0] = look ? look->gaze_x : 0;
    hf.look_to[1] = look ? look->gaze_y : 0;
    hf.look_to[2] = look ? look->turn_x : e->turn_x;
    hf.look_to[3] = look ? look->turn_y : e->turn_y;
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
    hf.hair_v += (w * w * (to - hf.hair) - 2.f * HAIR_DAMPING * w * hf.hair_v) * dt;
    hf.hair += hf.hair_v * dt;
    if (fabsf(hf.hair - to) < .05f && fabsf(hf.hair_v) < .5f) {
        hf.hair = to;
        hf.hair_v = 0;
    }
}


static void layers_tick(uint32_t now) {
    bool changed = false;
    const float dt = fminf((float) (now - hf.spring_ms) / 1000.f, .05f);
    hf.spring_ms = now;
    if (dt > 0) {
        hair_step(dt);
        // Drawn again once they are most of a pixel from where they are drawn: at rest near half a pixel, the motion
        // sensor's noise would swing them a pixel back and forth, and each swing composes most of her
        if (fabsf(hf.hair - hf.sway_px) >= HAIR_REDRAW_PX) {
            hf.sway_px = (int16_t) lroundf(hf.hair);
            changed = true;
        }
    }
    if (hf.blink_step < hf.blink_steps && (int32_t) (now - hf.blink_until) >= 0) {
        hf.blink_step++;
        hf.blink_until = now + (hf.blink_step < hf.blink_steps ? hf.blink_seq[hf.blink_step].ms : 0);
        changed = true;
    }
    for (int i = 0; i < 4; i++) {
        const float d = hf.look_to[i] - hf.look[i];
        if (d != 0) {
            hf.look[i] = fabsf(d) < .01f ? hf.look_to[i] : hf.look[i] + d * anim.ease;
            changed = true;
        }
    }
    if ((hf.pass[0] || hf.pass[1]) && (int32_t) (now - hf.pass_until) >= 0) {
        hf.pass[0] = hf.pass[1] = false;
        changed = true;
    }
    // Her blush comes and goes; while it goes, its skin is still the one fading. One blush changing to another fades
    // in as the one before fades out (each skin is only what differs from her calm one)
    const bool blushing = hf.shown != NULL && strcmp(hf.shown->face, "calm") != 0;
    if (blushing && (hf.blush_face == NULL || strcmp(hf.blush_face, hf.shown->face) != 0)) {
        if (hf.blush_face != NULL && hf.blush > 0 && hf.blush >= hf.under) {
            hf.under_face = hf.blush_face;      // what shows most fades out
            hf.under = hf.blush;
        }
        hf.blush_face = hf.shown->face;
        hf.blush = 0;
        changed = true;
    }
    const float blush_to = blushing ? 1.f : 0.f;
    if (dt > 0 && (hf.blush != blush_to || hf.under > 0)) {
        const float step = dt / anim.blush_s;
        hf.blush = fabsf(blush_to - hf.blush) <= step ? blush_to : hf.blush + (blush_to > hf.blush ? step : -step);
        hf.under = hf.under <= step ? 0 : hf.under - step;
        if (hf.under == 0) {
            hf.under_face = NULL;
        }
        changed = true;
    }
    if (wear_step(now)) {
        changed = true;
    }
    float *offsets[] = {hf.iris_off[0], hf.iris_off[1], hf.brow_off[0], hf.brow_off[1]};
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
    if ((int32_t) (now - hf.next_layers_stats) >= 0) {
        hf.next_layers_stats = now + LAYERS_STATS_MS;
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
    if (!hf.talking) {
        hf.mouth_now = NULL;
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
                hf.brow_off[i][0] += ox - nx;
                hf.brow_off[i][1] += oy - ny;
            }
        }
        if (strcmp(old[i], now[i]) == 0) {
            continue;
        }
        const bool was_open = face_layers_iris(old[i], i, &ox, &oy), open = face_layers_iris(now[i], i, &nx, &ny);
        if (was_open && open) {
            hf.iris_off[i][0] += ox - nx;
            hf.iris_off[i][1] += oy - ny;
        } else {
            hf.iris_off[i][0] = hf.iris_off[i][1] = 0;
        }
        float hx, hy;
        if (was_open != open && face_layers_iris(anim.pass_lid, i, &hx, &hy)) {
            hf.pass[i] = true;
            hf.pass_until = lv_tick_get() + anim.pass_ms;
        }
    }
}


static void show_expression(const expression_t *e) {
    if (hf.shown != NULL) {
        move_parts(hf.shown, e);
    }
    hf.shown = e;
    hf.blink_steps = 0;        // stop a blink under way
    apply_rest();
}


// ---- Her own life: blinking, glancing, the demo ---------------------------------------------------------------

static void blink(void) {
    const bool twice = anim.double_in > 0 && face_random() % anim.double_in == 0 && anim.twice_n > 0;
    hf.blink_seq = twice ? anim.twice : anim.once;
    hf.blink_step = 0;
    hf.blink_steps = twice ? anim.twice_n : anim.once_n;
    hf.blink_until = lv_tick_get() + hf.blink_seq[0].ms;
    layers_show(false);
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
    return h != NULL ? h : &hf.exprs[0];
}


// Show an emotion: one she can hold lasts as an emotion; a moment shows for its time, then its settled face is the
// emotion (or, with none, what she showed before stays)
static void begin_emotion(const expression_t *e, uint32_t now) {
    const moment_t *m = moment_of(e);
    const expression_t *keep = settled(e);
    if (keep != NULL) {
        hf.expr = keep;
        hf.emotion_until = now + EMOTION_MS;
    }
    show_expression(e);
    hf.react_until = m != NULL ? now + m->ms : 0;
}


// ---- Her clock ------------------------------------------------------------------------------------------------

static void take_snapshot(void);

void her_face_tick(uint32_t now, bool speaking) {
    take_snapshot();
    if (!hf.ready || asleep) {
        return;
    }
    if (hf.react_until != 0 && (int32_t) (now - hf.react_until) >= 0) {
        hf.react_until = 0;
        show_expression(hf.expr);
    }
    // An emotion fades back to her mood, once she has finished speaking
    if (hf.emotion_until != 0 && !speaking && (int32_t) (now - hf.emotion_until) >= 0) {
        hf.emotion_until = 0;
        hf.expr = hf.mood;
        if (hf.react_until == 0) {
            show_expression(hf.expr);
        }
    }

    // Where she looks: told, at a touch, or around by herself now and then
    if (hf.gaze_held && (int32_t) (now - hf.gaze_until) >= 0) {
        hf.gaze_held = false;
        hf.gaze = NULL;
        hf.next_glance = now + rand_between(anim.glance_after[0], anim.glance_after[1]);
        apply_rest();
    } else if (!hf.gaze_held && (int32_t) (now - hf.next_glance) >= 0) {
        hf.gaze = hf.gaze == NULL && anim.looks_n > 0 ? anim.looks[face_random() % anim.looks_n].name : NULL;
        hf.next_glance = now + (hf.gaze ? rand_between(anim.glance_look[0], anim.glance_look[1])
                                        : rand_between(anim.glance_rest[0], anim.glance_rest[1]));
        apply_rest();
    }

    // Blinking, unless her eyes are shut already (an eye is open where her pack has its iris)
    if ((int32_t) (now - hf.next_blink) >= 0) {
        hf.next_blink = now + rand_between(anim.blink_every[0], anim.blink_every[1]);
        float x, y;
        if (!hf.held && (face_layers_iris(hf.shown->eyeL, 0, &x, &y) || face_layers_iris(hf.shown->eyeR, 1, &x, &y))) {
            blink();
        }
    }

    layers_tick(now);
}


void her_face_talk(uint32_t now) {
    if ((int32_t) (now - hf.next_mouth_ms) >= 0) {
        hf.mouth_now = anim.talk[face_random() % anim.talk_n];   // NULL: her expression's own mouth
        layers_show(false);
        hf.next_mouth_ms = now + rand_between(anim.talk_every[0], anim.talk_every[1]);
    }
}


void her_face_talking(bool on) {
    hf.talking = on;
    if (!on) {
        hf.mouth_now = NULL;
        layers_show(false);
    }
}


void her_face_spoke(uint32_t now) {
    if (hf.emotion_until != 0 && (int32_t) (now + EMOTION_MS - hf.emotion_until) > 0) {
        hf.emotion_until = now + EMOTION_MS;
    }
}


void her_face_show_nth(unsigned n, uint32_t now) {
    hf.expr = &hf.exprs[n % hf.expr_count];
    hf.emotion_until = now + EMOTION_MS;
    show_expression(hf.expr);
}


// ---- Starting, and ending ---------------------------------------------------------------------------------------

bool her_face_begin(lv_obj_t *picture) {
    memset(&hf, 0, sizeof(hf));
    face_layers_close();        // composed anew: her state starts again, and the frame may be another
    planes_on_uncover(uncovered);
    anim = ANIMATION;
    hf.expr_count = load_layered_expressions();
    load_animation();
    hf.exprs = layered_expressions;
    if (hf.expr_count == 0) {
        return false;
    }
    hf.picture = picture;
    hf.mood = hf.expr = hf.shown = &hf.exprs[0];
    const uint32_t now = lv_tick_get();
    hf.next_blink = now + 1500;
    hf.next_glance = now + 3000;
    hf.ready = true;
    return true;
}


void her_face_end(void) {
    hf.ready = false;
    face_layers_close();
}


void her_face_show(bool all) {
    layers_show(all);
}


void her_face_hold(bool held) {
    hf.held = held;
}


bool her_face_dark(void) {
    return asleep;
}


void her_face_on_shown(void (*cb)(const char *name)) {
    on_shown = cb;
}


// ---- What other tasks ask of her face: each a command, run on the screen's task (screen.h, ADR-010). A function
// checks what it is given and returns at once; the change happens there within 10 ms ----

#define NAME_MAX_LEN 24

static void do_express(void *arg) {
    const expression_t *e = find_expression(arg);
    if (e != NULL && hf.ready) {
        begin_emotion(e, lv_tick_get());
        if (on_shown != NULL) {
            on_shown(arg);
        }
    }
}

bool her_face_express(const char *name) {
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
    if (!hf.ready || (!none && find_item(name) == NULL)) {
        if (!none) {
            face_pack_unwear(name);                     // not put on: what her_face_wear took is let go
        }
        return;
    }
    char *slot = wr.worn[a->kind];
    if (strcmp(slot, none ? "" : name) == 0) {
        if (!none) {
            face_pack_unwear(name);                     // worn already: what her_face_wear took is let go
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

bool her_face_wear(wear_kind_t kind, const char *item, const char *by, char *err, size_t err_size) {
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

size_t her_face_wardrobe_text(char *out, size_t size) {
    size_t at = 0;
    out[0] = '\0';
    for (int i = 0; i < wr.n && at < size; i++) {
        at += snprintf(out + at, size - at, "%s\t%s\t%s\n", KIND_NAME[wr.items[i].kind], wr.items[i].name,
                       wr.items[i].words);
    }
    return at < size ? at : size - 1;
}

void her_face_worn_words(char *out, size_t size) {
    const char *acc = wr.chosen[WEAR_ACCESSORY], *look = wr.chosen[WEAR_MAKEUP];
    snprintf(out, size, "%s; %s; %s", words_of(wr.chosen[WEAR_OUTFIT]), acc[0] ? words_of(acc) : "nothing in your hair",
             look[0] ? words_of(look) : "no makeup");
}

bool her_face_worn(wear_kind_t kind, char *out, size_t size) {
    snprintf(out, size, "%s", wr.chosen[kind]);
    return wr.n > 0;
}

int her_face_wardrobe_items(wear_kind_t kind, char *out, size_t size) {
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

size_t her_face_wardrobe(char *buf, size_t size) {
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
    if (e == NULL || !hf.ready) {
        return;
    }
    e = holdable(e);
    const bool changed = hf.mood != e;
    hf.mood = e;
    if (hf.emotion_until == 0 && changed) {
        hf.expr = e;
        if (hf.react_until == 0) {
            show_expression(e);
        }
    }
}

bool her_face_mood(const char *name) {
    char n[NAME_MAX_LEN];
    if (find_expression(name) == NULL || snprintf(n, sizeof n, "%s", name) >= (int) sizeof n) {
        return false;
    }
    return screen_run(do_mood, n, sizeof n);
}


static void do_settle(void *arg) {
    (void) arg;
    if (!hf.ready) {
        return;
    }
    hf.emotion_until = 0;
    if (hf.expr != hf.mood) {
        hf.expr = hf.mood;
        if (hf.react_until == 0) {
            show_expression(hf.expr);
        }
    }
}

void her_face_settle(void) {
    screen_run(do_settle, NULL, 0);
}


void her_face_motion(float ax, float hang) {
    if (fixed_rng != 0) {
        return;                    // a recording made again: her bangs hang straight, as no motion repeats
    }
    motion_ax = ax;
    motion_hang = hang;
}


static void do_nudge(void *arg) {
    if (hf.ready) {
        hf.hair_v += *(float *) arg;
    }
}

void her_face_nudge(float vx) {
    screen_run(do_nudge, &vx, sizeof vx);
}


void her_face_set_dark(bool dark) {
    asleep = dark;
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
    if (!hf.ready || (l->direction[0] && gaze == NULL)) {
        return;
    }
    hf.gaze = gaze;
    hf.gaze_held = true;
    hf.gaze_until = lv_tick_get() + l->hold_ms;
    apply_rest();
}

bool her_face_look(const char *direction, uint32_t hold_ms) {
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
    if (!hf.ready) {
        return;
    }
    fixed_rng = seed;
    if (seed != 0) {
        // From rest: her first expression, at you, nothing under way; her blink and glance clocks from the seed
        const uint32_t now = lv_tick_get();
        hf.shown = hf.expr = hf.mood = &hf.exprs[0];
        hf.react_until = hf.emotion_until = 0;
        hf.gaze = NULL;
        hf.gaze_held = false;
        memset(hf.look, 0, sizeof(hf.look));
        memset(hf.look_to, 0, sizeof(hf.look_to));
        memset(hf.iris_off, 0, sizeof(hf.iris_off));
        memset(hf.brow_off, 0, sizeof(hf.brow_off));
        hf.pass[0] = hf.pass[1] = false;
        hf.blush = 0;
        hf.blush_face = NULL;
        hf.under = 0;
        hf.under_face = NULL;
        hf.blink_steps = 0;
        hf.hair = hf.hair_v = 0;
        hf.sway_px = 0;
        motion_ax = motion_hang = 0;
        hf.spring_ms = now;
        hf.next_blink = now + rand_between(anim.blink_every[0], anim.blink_every[1]);
        hf.next_glance = now + rand_between(anim.glance_rest[0], anim.glance_rest[1]);
        layers_show(true);
    }
}

void her_face_fix(uint32_t seed) {
    screen_run(do_fix, &seed, sizeof seed);
}


// Her state for other tasks, copied by the screen's task at each tick of her clock
typedef struct {
    bool face, asleep;
    char mood[NAME_MAX_LEN], expr[NAME_MAX_LEN], shown[NAME_MAX_LEN], gaze[NAME_MAX_LEN];
    char outfit[ITEM_LEN], accessory[ITEM_LEN], makeup[ITEM_LEN];
} snapshot_t;

static snapshot_t snap;
static portMUX_TYPE snap_lock = portMUX_INITIALIZER_UNLOCKED;

static void take_snapshot(void) {
    snapshot_t s = {.face = hf.ready};
    if (hf.ready) {
        s.asleep = asleep;
        snprintf(s.mood, sizeof s.mood, "%s", hf.mood->name);
        snprintf(s.expr, sizeof s.expr, "%s", hf.expr->name);
        snprintf(s.shown, sizeof s.shown, "%s", hf.shown->name);
        snprintf(s.gaze, sizeof s.gaze, "%s", hf.gaze ? hf.gaze : "centre");
        snprintf(s.outfit, sizeof s.outfit, "%s", wr.worn[WEAR_OUTFIT]);
        snprintf(s.accessory, sizeof s.accessory, "%s", wr.worn[WEAR_ACCESSORY]);
        snprintf(s.makeup, sizeof s.makeup, "%s", wr.worn[WEAR_MAKEUP]);
    }
    taskENTER_CRITICAL(&snap_lock);
    snap = s;
    taskEXIT_CRITICAL(&snap_lock);
}

bool her_face_status(char *buf, size_t size) {
    taskENTER_CRITICAL(&snap_lock);
    const snapshot_t s = snap;
    taskEXIT_CRITICAL(&snap_lock);
    snprintf(buf, size, "\"asleep\":%s,\"mood\":\"%s\",\"expression\":\"%s\",\"shown\":\"%s\",\"gaze\":\"%s\","
             "\"wears\":\"%s\",\"accessory\":\"%s\",\"makeup\":\"%s\"", s.asleep ? "true" : "false", s.mood, s.expr, s.shown,
             s.gaze, s.outfit, s.accessory, s.makeup);
    return s.face;
}
