// recall: a keyword search over her memory files and her earlier conversations.
// Words in Latin letters match case-insensitively; Chinese matches by pairs of characters.
#include "hx.h"
#include <stdlib.h>
#include <string.h>

#define MAX_TERMS 16
#define MAX_HITS 10
#define SNIP 160

typedef struct {
    char t[MAX_TERMS][32];
    int n;
} terms_t;

typedef struct {
    int score;
    buf_t text;
} hit_t;

static size_t clen(unsigned char c) { return c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1; }

static void add(terms_t *q, const char *s, size_t n) {
    if (q->n >= MAX_TERMS || !n || n >= sizeof q->t[0]) return;
    for (int i = 0; i < q->n; i++)
        if (strlen(q->t[i]) == n && !memcmp(q->t[i], s, n)) return;
    memcpy(q->t[q->n], s, n);
    q->t[q->n][n] = 0;
    q->n++;
}

static void parse_query(const char *s, terms_t *q) {
    while (*s) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x80) {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) {
                s++;
                continue;
            }
            char w[32];
            size_t k = 0;
            while (*s && k < sizeof w - 1) {
                c = (unsigned char)*s;
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) break;
                w[k++] = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
                s++;
            }
            if (k >= 2) add(q, w, k);
        } else {
            // a run of non-ASCII characters: pairs of characters, or the one alone
            const char *run = s;
            int chars = 0;
            while (*s && (unsigned char)*s >= 0x80) s += clen((unsigned char)*s), chars++;
            if (chars == 1) add(q, run, (size_t)(s - run));
            for (const char *p = run; p < s; p += clen((unsigned char)*p)) {
                const char *p2 = p + clen((unsigned char)*p);
                if (p2 >= s) break;
                add(q, p, (size_t)(p2 + clen((unsigned char)*p2) - p));
            }
        }
    }
}

// Scores one passage and, if it is among the best, keeps a snippet of it.
static void consider(const terms_t *q, const char *label, const char *text, size_t n, hit_t *hits, int limit) {
    if (!n) return;
    char *low = hx_strndup(text, n);
    if (!low) return;
    for (size_t i = 0; i < n; i++)
        if (low[i] >= 'A' && low[i] <= 'Z') low[i] += 32;
    int distinct = 0, total = 0;
    const char *first = NULL;
    for (int i = 0; i < q->n; i++) {
        int c = 0;
        for (const char *s = low; (s = strstr(s, q->t[i])); s += strlen(q->t[i])) {
            if (!first || s < first) first = s;
            c++;
        }
        if (c) distinct++, total += c;
    }
    int score = distinct * 10 + (total < 9 ? total : 9);
    int worst = 0;
    for (int i = 1; i < limit; i++)
        if (hits[i].score < hits[worst].score) worst = i;
    if (distinct && score > hits[worst].score) {
        size_t at = (size_t)(first - low);
        size_t from = at > SNIP ? at - SNIP : 0, to = at + SNIP < n ? at + SNIP : n;
        while (from > 0 && ((unsigned char)text[from] & 0xC0) == 0x80) from--;
        while (to < n && ((unsigned char)text[to] & 0xC0) == 0x80) to++;
        buf_t *b = &hits[worst].text;
        buf_reset(b);
        buf_printf(b, "%s: %s", label, from ? "…" : "");
        for (size_t i = from; i < to; i++) buf_put(b, text[i] == '\n' ? " " : &text[i], 1);
        if (to < n) buf_puts(b, "…");
        hits[worst].score = score;
    }
    hx_free(low);
}

typedef struct {
    const terms_t *q;
    hit_t *hits;
    int limit, conv;
    const char *file;
    char when[64];
} scan_t;

static void mem_line(void *ctx, const char *s, size_t n, int no) {
    scan_t *sc = ctx;
    char label[200];
    snprintf(label, sizeof label, "/%s line %d", sc->file, no);
    consider(sc->q, label, s, n, sc->hits, sc->limit);
}

static void conv_line(void *ctx, const char *s, size_t n, int no) {
    scan_t *sc = ctx;
    (void)no;
    if (n && *s == ',') s++, n--;
    jarena_t a = {0};
    jv_t *m = json_parse(&a, s, n);
    const char *role = jstr(jget(m, "role"), "");
    const jv_t *c = jget(m, "content");
    if (c && c->t == J_STR) {   // the device's line: a user message whose content is one string (a system one once)
        const char *t = strstr(c->s, "The time: ");
        if (t) {
            t += 10;
            const char *e = strchr(t, '.');
            snprintf(sc->when, sizeof sc->when, "%.*s", e ? (int)(e - t) : 40, t);
        }
    } else {
        buf_t text = {0};
        for (const jv_t *b = c && c->t == J_ARR ? c->kid : NULL; b; b = b->next)
            if (!strcmp(jstr(jget(b, "type"), ""), "text")) {
                if (text.n) buf_puts(&text, " ");
                buf_puts(&text, jstr(jget(b, "text"), ""));
            }
        char label[160];
        snprintf(label, sizeof label, "conversation %d, %s, %s", sc->conv, sc->when[0] ? sc->when : "time unknown",
                 !strcmp(role, "user") ? "the owner said" : "you said");
        if (text.n) consider(sc->q, label, text.p, text.n, sc->hits, sc->limit);
        buf_free(&text);
    }
    jarena_free(&a);
}

static void scan_memories(scan_t *sc, const char *rel, int depth) {
    char p[300];
    store_path(p, sizeof p, rel);
    int n;
    plat_dirent_t *ents = dir_list(p, &n);
    for (int i = 0; i < n; i++) {
        char sub[300];
        snprintf(sub, sizeof sub, "%s/%s", rel, ents[i].name);
        if (ents[i].dir) {
            if (depth < 4) scan_memories(sc, sub, depth + 1);
        } else {
            sc->file = sub;
            store_each_line(sub, mem_line, sc);
        }
    }
    hx_free(ents);
}

bool recall_search(const char *query, int limit, int skip_conv, buf_t *out) {
    terms_t q = {0};
    parse_query(query, &q);
    if (!q.n) return buf_puts(out, "No words to look for in that query."), false;
    hit_t hits[MAX_HITS];
    memset(hits, 0, sizeof hits);
    scan_t sc = {&q, hits, limit, 0, NULL, ""};
    scan_memories(&sc, "memories", 0);
    for (int c = 1; c < skip_conv; c++) {
        char rel[40];
        snprintf(rel, sizeof rel, "conv/%06d.jsonl", c);
        sc.conv = c;
        sc.when[0] = 0;
        store_each_line(rel, conv_line, &sc);
    }
    int shown = 0;
    for (int round = 0; round < limit; round++) {  // best first
        int best = -1;
        for (int i = 0; i < limit; i++)
            if (hits[i].score && (best < 0 || hits[i].score > hits[best].score)) best = i;
        if (best < 0) break;
        buf_printf(out, "%d. ", ++shown);
        buf_put(out, hits[best].text.p, hits[best].text.n);
        buf_puts(out, "\n");
        hits[best].score = 0;
    }
    for (int i = 0; i < MAX_HITS; i++) buf_free(&hits[i].text);
    if (!shown) buf_printf(out, "Nothing found for: %s", query);
    return true;
}
