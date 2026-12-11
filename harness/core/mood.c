// Her feelings and her mood, after Xiaoman's in the Asuna project (its ADR-086 and affect.py; ADR-004 here).
// She records a feeling with the feel tool: its kind, how strong, why. Her mood is never stored: it is the sum of her
// feelings, each fading by its kind's half-life, and it falls into a band. Each turn she reads it as one paragraph,
// unless the band is a quiet one; her face rests on it. Only she records a feeling: the program never judges one.
#include "hx.h"
#include <math.h>
#include <string.h>

static const char FEELINGS[] = "feelings.jsonl";

typedef struct {
    const char *name;
    double half_h;      // how fast it fades
    int arousal;        // its arousal when she names none
    int sign;           // good (+1) or bad (-1)
    const char *pull;   // how it tends to colour what she does, as a tendency, never a rule
} kind_t;

// Xiaoman's kinds and half-lives; the ones about a person (gratitude, closeness, hurt) are left out: she has one
static const kind_t KINDS[] = {
    {"joy", 6, 15, 1, "your attention is open and you would like to share"},
    {"curiosity", 4, 15, 1, "you want to ask one more thing and get to the bottom of it"},
    {"satisfaction", 8, 0, 1, "you would like to tell how it came together"},
    {"calm", 12, 0, 1, "your tone is relaxed"},
    {"unease", 12, 15, -1, "you want to make sure before you say much"},
    {"sadness", 12, 0, -1, "you see to the one thing in front of you first"},
    {"irritation", 6, 15, -1, "you don't want to go round in circles: the important thing first"},
};
#define KIND_COUNT (sizeof KINDS / sizeof KINDS[0])

typedef struct { const char *word; int value; } word_t;
static const word_t INTENSITY[] = {{"slight", 8}, {"clear", 20}, {"strong", 40}};
static const word_t AROUSAL[] = {{"steady", 0}, {"stirred", 15}, {"agitated", 35}};
#define AROUSAL_HALF_H 2.0
#define VAL_LIMIT 100.0
#define ARL_LIMIT 100.0
#define KEEP_HALF_LIVES 10.0   // older than this, a feeling counts for under a thousandth of itself: dropped

// The bands, first match wins; a quiet band sends her nothing (there even a neutral line changed what Xiaoman did)
typedef struct {
    const char *name, *face, *expression;
    double val_min, val_max, arl_min;
    bool quiet;
} band_t;

static const band_t BANDS[] = {
    {"excited", "You are very excited right now; it is natural that it shows.", "smile", 25, 1e9, 55, false},
    {"happy", "You are in a happy mood.", "smile", 25, 1e9, -1, false},
    {"fine", "", "neutral", 8, 1e9, -1, true},
    {"agitated", "You feel agitated right now; your words may come out sharp.", "angry", -1e9, -25, 55, false},
    {"low", "You are feeling low; you don't have to act as if nothing is wrong.", "sad", -1e9, -25, -1, false},
    {"a bit down", "You feel a bit down; you don't have to force cheer.", "sad", -1e9, -8, -1, false},
    {"calm", "", "neutral", -1e9, 1e9, -1, true},
};
#define BAND_COUNT (sizeof BANDS / sizeof BANDS[0])

static const kind_t *kind_of(const char *name) {
    for (size_t i = 0; i < KIND_COUNT; i++)
        if (!strcmp(KINDS[i].name, name)) return &KINDS[i];
    return NULL;
}

// ---- the projection ----

#define TOP 2
typedef struct {
    int64_t now;
    double val, arl;
    struct { double weight, val; const kind_t *kind; int64_t at; char why[160]; } top[TOP];
} projection_t;

static void count_line(void *ctx, const char *line, size_t n, int no) {
    (void)no;
    projection_t *p = ctx;
    jarena_t a = {0};
    jv_t *v = json_parse(&a, line, n);
    const kind_t *k = v ? kind_of(jstr(jget(v, "kind"), "")) : NULL;
    if (k) {
        const int64_t at = (int64_t)jnum(jget(v, "t"), 0);
        const double age_h = at <= p->now ? (double)(p->now - at) / 3600.0 : -1;
        if (age_h >= 0) {
            const double val = jnum(jget(v, "val"), 0) * pow(0.5, age_h / k->half_h);
            const double arl = jnum(jget(v, "arl"), 0) * pow(0.5, age_h / AROUSAL_HALF_H);
            p->val += val;
            p->arl += arl;
            const double w = fabs(val) + fabs(arl);
            for (int i = 0; i < TOP && w >= 0.5; i++) {
                if (w > p->top[i].weight) {
                    memmove(&p->top[i + 1], &p->top[i], sizeof p->top[0] * (TOP - 1 - i));
                    p->top[i].weight = w;
                    p->top[i].val = val;
                    p->top[i].kind = k;
                    p->top[i].at = at;
                    snprintf(p->top[i].why, sizeof p->top[i].why, "%s", jstr(jget(v, "why"), ""));
                    break;
                }
            }
        }
    }
    jarena_free(&a);
}

static void project(int64_t now, projection_t *p) {
    memset(p, 0, sizeof *p);
    p->now = now;
    store_each_line(FEELINGS, count_line, p);
    p->val = fmax(-VAL_LIMIT, fmin(VAL_LIMIT, p->val));
    p->arl = fmax(0, fmin(ARL_LIMIT, p->arl));
}

static const band_t *band_of(const projection_t *p) {
    for (size_t i = 0; i < BAND_COUNT; i++) {
        const band_t *b = &BANDS[i];
        if (p->val >= b->val_min && p->val <= b->val_max && p->arl >= b->arl_min) return b;
    }
    return &BANDS[BAND_COUNT - 1];
}

// "slight", "clear", "strong" for what a feeling has faded to, or "faint" below a slight one's half
static const char *strength_now(double v) {
    v = fabs(v);
    const char *w = "faint";
    if (v >= INTENSITY[0].value / 2.0) w = INTENSITY[0].word;
    for (size_t i = 1; i < sizeof INTENSITY / sizeof INTENSITY[0]; i++)
        if (v >= (INTENSITY[i - 1].value + INTENSITY[i].value) / 2.0) w = INTENSITY[i].word;
    return w;
}

static void age_words(int64_t seconds, char *out, size_t n) {
    const int64_t min = seconds / 60, h = seconds / 3600;
    if (min < 2) snprintf(out, n, "just now");
    else if (h < 1) snprintf(out, n, "%d minutes ago", (int)min);
    else if (h < 2) snprintf(out, n, "an hour ago");
    else if (h < 24) snprintf(out, n, "%d hours ago", (int)h);
    else snprintf(out, n, "%d days ago", (int)(h / 24));
}

const char *mood_band(int64_t now) {
    projection_t p;
    project(now, &p);
    return band_of(&p)->name;
}

const char *mood_expression(int64_t now) {
    projection_t p;
    project(now, &p);
    return band_of(&p)->expression;
}

void mood_paragraph(int64_t now, buf_t *out) {
    projection_t p;
    project(now, &p);
    const band_t *b = band_of(&p);
    if (b->quiet || !p.top[0].kind) return;
    buf_printf(out, "%s Mainly because:", b->face);
    for (int i = 0; i < TOP && p.top[i].kind; i++) {
        char age[32];
        age_words(now - p.top[i].at, age, sizeof age);
        buf_printf(out, "%s %s (%s, %s)", i ? ";" : "", p.top[i].kind->name, strength_now(p.top[i].val), age);
        if (p.top[i].why[0]) buf_printf(out, ": %s", p.top[i].why);
    }
    buf_printf(out, ". Right now %s.", p.top[0].kind->pull);
}

// ---- recording ----

typedef struct { int64_t now; buf_t keep; int dropped; } prune_t;

static void prune_line(void *ctx, const char *line, size_t n, int no) {
    (void)no;
    prune_t *p = ctx;
    jarena_t a = {0};
    jv_t *v = json_parse(&a, line, n);
    const kind_t *k = v ? kind_of(jstr(jget(v, "kind"), "")) : NULL;
    const int64_t at = v ? (int64_t)jnum(jget(v, "t"), 0) : 0;
    if (k && (double)(p->now - at) / 3600.0 < KEEP_HALF_LIVES * k->half_h) {
        buf_put(&p->keep, line, n);
        buf_puts(&p->keep, "\n");
    } else {
        p->dropped++;
    }
    jarena_free(&a);
}

static int word_value(const char *w, const word_t *table, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (!strcmp(table[i].word, w)) return table[i].value;
    return -1;
}

bool feel_record(const jv_t *in, buf_t *out) {
    const char *kind = jstr(jget(in, "kind"), ""), *intensity = jstr(jget(in, "intensity"), "");
    const char *arousal = jstr(jget(in, "arousal"), NULL), *why = jstr(jget(in, "why"), "");
    const kind_t *k = kind_of(kind);
    const int iv = word_value(intensity, INTENSITY, 3);
    const int av = arousal ? word_value(arousal, AROUSAL, 3) : k ? k->arousal : 0;
    if (!k) {
        buf_printf(out, "No kind \"%s\": joy, curiosity, satisfaction, calm, unease, sadness or irritation.", kind);
        return false;
    }
    if (iv < 0) return buf_printf(out, "No intensity \"%s\": slight, clear or strong.", intensity), false;
    if (av < 0) return buf_printf(out, "No arousal \"%s\": steady, stirred or agitated, or leave it out.", arousal), false;
    if (!*why) return buf_puts(out, "Say why: what it is about."), false;

    const int64_t now = plat_epoch();
    prune_t pr = {now, {0}, 0};
    store_each_line(FEELINGS, prune_line, &pr);
    buf_printf(&pr.keep, "{\"t\":%lld,\"kind\":\"%s\",\"val\":%d,\"arl\":%d,\"why\":", (long long)now, k->name,
               iv * k->sign, av);
    buf_json_str(&pr.keep, why, strlen(why));
    buf_puts(&pr.keep, "}\n");
    bool written;
    if (pr.dropped) {
        written = !pr.keep.oom && store_write(FEELINGS, pr.keep.p, pr.keep.n);   // the old ones gone
    } else {
        size_t start = pr.keep.n - 1;                                             // only the new line
        while (start > 0 && pr.keep.p[start - 1] != '\n') start--;
        written = !pr.keep.oom && store_append(FEELINGS, pr.keep.p + start, pr.keep.n - start);
    }
    buf_free(&pr.keep);
    if (!written) return buf_puts(out, "Could not write it: the storage is full or failing."), false;
    buf_printf(out, "Recorded: %s, %s. Your mood now: %s.", k->name, intensity, mood_band(now));
    return true;
}
