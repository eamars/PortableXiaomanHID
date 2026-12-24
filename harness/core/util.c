// Counted memory, buffers, JSON, storage and settings.
#include "hx.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- memory
hx_mem_t hx_mem = {0, 0, (size_t)-1, 0};
#define HDR 16

void *hx_alloc(size_t n) {
    if (hx_mem.now + n + HDR > hx_mem.cap) {
        hx_mem.fails++;
        return NULL;
    }
    char *p = plat_alloc(n + HDR);
    if (!p) {
        hx_mem.fails++;
        return NULL;
    }
    *(size_t *)p = n;
    // Her task is not the only one here: the remote control and the settings build buffers and parse JSON too
    const size_t now = plat_count(&hx_mem.now, (ptrdiff_t)(n + HDR));
    if (now > hx_mem.peak) hx_mem.peak = now;
    return p + HDR;
}

void hx_free(void *p) {
    if (!p) return;
    char *h = (char *)p - HDR;
    plat_count(&hx_mem.now, -(ptrdiff_t)(*(size_t *)h + HDR));
    plat_free(h);
}

void *hx_realloc(void *p, size_t n) {
    if (!p) return hx_alloc(n);
    size_t old = *(size_t *)((char *)p - HDR);
    void *q = hx_alloc(n);
    if (!q) return NULL;
    memcpy(q, p, old < n ? old : n);
    hx_free(p);
    return q;
}

char *hx_strndup(const char *s, size_t n) {
    char *d = hx_alloc(n + 1);
    if (!d) return NULL;
    memcpy(d, s, n);
    d[n] = 0;
    return d;
}

// ---------------------------------------------------------------- buffers
bool buf_put(buf_t *b, const void *p, size_t n) {
    if (b->oom) return false;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (cap < b->n + n + 1) cap *= 2;
        char *q = hx_realloc(b->p, cap);
        if (!q) {
            b->oom = true;
            return false;
        }
        b->p = q;
        b->cap = cap;
    }
    memcpy(b->p + b->n, p, n);
    b->n += n;
    b->p[b->n] = 0;
    return true;
}

bool buf_puts(buf_t *b, const char *s) { return buf_put(b, s, strlen(s)); }

bool buf_printf(buf_t *b, const char *fmt, ...) {
    char tmp[512];
    va_list ap;
    va_start(ap, fmt);
    int k = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (k < 0) return false;
    if ((size_t)k < sizeof tmp) return buf_put(b, tmp, (size_t)k);
    char *big = hx_alloc((size_t)k + 1);
    if (!big) {
        b->oom = true;
        return false;
    }
    va_start(ap, fmt);
    vsnprintf(big, (size_t)k + 1, fmt, ap);
    va_end(ap);
    bool ok = buf_put(b, big, (size_t)k);
    hx_free(big);
    return ok;
}

void buf_json_str(buf_t *b, const char *s, size_t n) {
    buf_put(b, "\"", 1);
    size_t run = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        const char *esc = NULL;
        char u[8];
        if (c == '"') esc = "\\\"";
        else if (c == '\\') esc = "\\\\";
        else if (c == '\n') esc = "\\n";
        else if (c == '\r') esc = "\\r";
        else if (c == '\t') esc = "\\t";
        else if (c < 0x20) {
            snprintf(u, sizeof u, "\\u%04x", c);
            esc = u;
        }
        if (esc) {
            buf_put(b, s + i - run, run);
            run = 0;
            buf_puts(b, esc);
        } else {
            run++;
        }
    }
    buf_put(b, s + n - run, run);
    buf_put(b, "\"", 1);
}

void buf_reset(buf_t *b) {
    b->n = 0;
    if (b->p) b->p[0] = 0;
}

void buf_free(buf_t *b) {
    hx_free(b->p);
    memset(b, 0, sizeof *b);
}

// ---------------------------------------------------------------- JSON
struct jchunk {
    jchunk_t *next;
    size_t used, cap;
    char mem[];
};

static void *ja_alloc(jarena_t *a, size_t n) {
    n = (n + 7) & ~(size_t)7;
    jchunk_t *c = a->head;
    if (!c || c->used + n > c->cap) {
        size_t cap = n > 4096 ? n : 4096;
        c = hx_alloc(sizeof(jchunk_t) + cap);
        if (!c) return NULL;
        c->next = a->head;
        c->used = 0;
        c->cap = cap;
        a->head = c;
    }
    void *p = c->mem + c->used;
    c->used += n;
    return p;
}

void jarena_free(jarena_t *a) {
    while (a->head) {
        jchunk_t *n = a->head->next;
        hx_free(a->head);
        a->head = n;
    }
}

typedef struct {
    jarena_t *a;
    const char *p, *end;
    int depth;
} jp_t;

static void ws(jp_t *j) {
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\n' || *j->p == '\r' || *j->p == '\t')) j->p++;
}

static int hex4(const char *p) {
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}

static size_t utf8(char *o, unsigned cp) {
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | cp >> 6); o[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) { o[0] = (char)(0xE0 | cp >> 12); o[1] = (char)(0x80 | (cp >> 6 & 63)); o[2] = (char)(0x80 | (cp & 63)); return 3; }
    o[0] = (char)(0xF0 | cp >> 18); o[1] = (char)(0x80 | (cp >> 12 & 63)); o[2] = (char)(0x80 | (cp >> 6 & 63)); o[3] = (char)(0x80 | (cp & 63));
    return 4;
}

// Parses a string at j->p (on the opening quote) into the arena.
static const char *jp_str(jp_t *j, size_t *len) {
    const char *s = ++j->p;
    const char *q = s;
    while (q < j->end && *q != '"') q += (*q == '\\') ? 2 : 1;
    if (q >= j->end) return NULL;
    char *o = ja_alloc(j->a, (size_t)(q - s) + 1);
    if (!o) return NULL;
    size_t k = 0;
    while (j->p < q) {
        char c = *j->p++;
        if (c != '\\') { o[k++] = c; continue; }
        c = *j->p++;
        switch (c) {
        case 'n': o[k++] = '\n'; break;
        case 't': o[k++] = '\t'; break;
        case 'r': o[k++] = '\r'; break;
        case 'b': o[k++] = '\b'; break;
        case 'f': o[k++] = '\f'; break;
        case 'u': {
            if (q - j->p < 4) return NULL;
            int cp = hex4(j->p);
            if (cp < 0) return NULL;
            j->p += 4;
            if (cp >= 0xD800 && cp < 0xDC00 && q - j->p >= 6 && j->p[0] == '\\' && j->p[1] == 'u') {
                int lo = hex4(j->p + 2);
                if (lo >= 0xDC00 && lo < 0xE000) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    j->p += 6;
                }
            }
            k += utf8(o + k, (unsigned)cp);  // never longer than the escape it replaces
            break;
        }
        default: o[k++] = c;
        }
    }
    j->p = q + 1;
    o[k] = 0;
    *len = k;
    return o;
}

// A number at j->p. Apart from jp_val and never inlined into it: jp_val's frames nest, and the number's text would
// be in every one of them
#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
static bool jp_num(jp_t *j, double *out) {
    char tmp[64];
    size_t k = 0;
    while (j->p < j->end && k < sizeof tmp - 1 && strchr("+-0123456789.eE", *j->p)) tmp[k++] = *j->p++;
    tmp[k] = 0;
    char *e;
    *out = strtod(tmp, &e);
    return !*e;
}

// What is parsed nests 5 deep at most (a message, its content, a block, a tool's input); the limit is what the
// smallest stack that parses a body from the network holds (the remote control's)
#define JSON_DEPTH 32

static jv_t *jp_val(jp_t *j) {
    ws(j);
    if (j->p >= j->end || ++j->depth > JSON_DEPTH) return NULL;
    jv_t *v = ja_alloc(j->a, sizeof *v);
    if (!v) return NULL;
    memset(v, 0, sizeof *v);
    char c = *j->p;
    if (c == '{' || c == '[') {
        bool obj = c == '{';
        v->t = obj ? J_OBJ : J_ARR;
        j->p++;
        ws(j);
        jv_t **tail = &v->kid;
        if (j->p < j->end && *j->p == (obj ? '}' : ']')) {
            j->p++;
        } else {
            for (;;) {
                const char *key = NULL;
                size_t kn;
                if (obj) {
                    ws(j);
                    if (j->p >= j->end || *j->p != '"' || !(key = jp_str(j, &kn))) return NULL;
                    ws(j);
                    if (j->p >= j->end || *j->p++ != ':') return NULL;
                }
                jv_t *kid = jp_val(j);
                if (!kid) return NULL;
                kid->key = key;
                *tail = kid;
                tail = &kid->next;
                v->n++;
                ws(j);
                if (j->p >= j->end) return NULL;
                if (*j->p == ',') { j->p++; continue; }
                if (*j->p == (obj ? '}' : ']')) { j->p++; break; }
                return NULL;
            }
        }
    } else if (c == '"') {
        v->t = J_STR;
        if (!(v->s = jp_str(j, &v->n))) return NULL;
    } else if (c == 't' && j->end - j->p >= 4 && !memcmp(j->p, "true", 4)) {
        v->t = J_BOOL; v->b = true; j->p += 4;
    } else if (c == 'f' && j->end - j->p >= 5 && !memcmp(j->p, "false", 5)) {
        v->t = J_BOOL; j->p += 5;
    } else if (c == 'n' && j->end - j->p >= 4 && !memcmp(j->p, "null", 4)) {
        v->t = J_NULL; j->p += 4;
    } else if (c == '-' || (c >= '0' && c <= '9')) {
        v->t = J_NUM;
        if (!jp_num(j, &v->num)) return NULL;
    } else {
        return NULL;
    }
    j->depth--;
    return v;
}

jv_t *json_parse(jarena_t *a, const char *text, size_t n) {
    jp_t j = {a, text, text + n, 0};
    jv_t *v = jp_val(&j);
    if (!v) return NULL;
    ws(&j);
    return j.p == j.end ? v : NULL;
}

jv_t *jget(const jv_t *o, const char *key) {
    if (!o || o->t != J_OBJ) return NULL;
    for (jv_t *k = o->kid; k; k = k->next)
        if (!strcmp(k->key, key)) return k;
    return NULL;
}
const char *jstr(const jv_t *v, const char *d) { return v && v->t == J_STR ? v->s : d; }
double jnum(const jv_t *v, double d) { return v && v->t == J_NUM ? v->num : d; }
bool jbool(const jv_t *v, bool d) { return v && v->t == J_BOOL ? v->b : d; }

// ---------------------------------------------------------------- storage
store_t hx_store;

#define DIR_MAX 64

plat_dirent_t *dir_list(const char *path, int *n) {
    plat_dirent_t *ents = hx_alloc(DIR_MAX * sizeof *ents);
    *n = ents ? plat_list_dir(path, ents, DIR_MAX) : 0;
    if (*n < 0) *n = 0;
    return ents;
}

static long dir_bytes(const char *path) {
    int n;
    plat_dirent_t *ents = dir_list(path, &n);
    long sum = 0;
    for (int i = 0; i < n; i++) {
        char sub[300];
        snprintf(sub, sizeof sub, "%s/%s", path, ents[i].name);
        sum += ents[i].dir ? dir_bytes(sub) : ents[i].size;
    }
    hx_free(ents);
    return sum;
}

bool store_init(const char *root, size_t cap) {
    snprintf(hx_store.root, sizeof hx_store.root, "%s", root);
    size_t vol = plat_volume_bytes(root);
    hx_store.cap = cap < vol ? cap : vol;  // no more than the volume holds, whatever the settings say
    hx_store.written = 0;
    char p[300];
    if (!plat_mkdir(root)) return false;
    store_path(p, sizeof p, "conv");
    plat_mkdir(p);
    store_path(p, sizeof p, "memories");
    plat_mkdir(p);
    hx_store.used = (size_t)dir_bytes(root);
    return true;
}

void store_path(char *out, size_t n, const char *rel) { snprintf(out, n, "%s/%s", hx_store.root, rel); }

long store_size(const char *rel) {
    char p[300];
    store_path(p, sizeof p, rel);
    FILE *f = fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fclose(f);
    return n;
}

static bool room(size_t add, size_t freed) { return hx_store.used - freed + add <= hx_store.cap; }

bool store_append(const char *rel, const void *data, size_t n) {
    if (!room(n, 0)) return false;
    char p[300];
    store_path(p, sizeof p, rel);
    plat_writing(true);
    FILE *f = fopen(p, "ab");
    bool ok = f && fwrite(data, 1, n, f) == n;
    if (f) ok = (fflush(f) == 0) && ok, fclose(f);
    plat_writing(false);
    if (ok) {
        hx_store.used += n;
        hx_store.written += n;
    }
    return ok;
}

bool store_write(const char *rel, const void *data, size_t n) {
    long old = store_size(rel);
    size_t freed = old > 0 ? (size_t)old : 0;
    if (!room(n, freed)) return false;
    char p[300], tmp[310];
    store_path(p, sizeof p, rel);
    snprintf(tmp, sizeof tmp, "%s.new~", p);     // '~': no name of hers has it
    // Written whole beside it, then put in its place in one step: the old file or the new one, never part of one
    plat_writing(true);
    FILE *f = fopen(tmp, "wb");
    bool ok = f && fwrite(data, 1, n, f) == n;
    if (f) ok = (fflush(f) == 0) && ok, fclose(f);
    if (ok) ok = plat_rename(tmp, p);
    else plat_remove_file(tmp);
    plat_writing(false);
    if (!ok) return false;
    hx_store.used = hx_store.used - freed + n;
    hx_store.written += n;
    return true;
}

bool store_read(const char *rel, buf_t *out, size_t max) {
    long n = store_size(rel);
    if (n < 0 || (size_t)n > max) return false;
    char p[300];
    store_path(p, sizeof p, rel);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    buf_reset(out);
    char tmp[4096];
    size_t k;
    while ((k = fread(tmp, 1, sizeof tmp, f)) > 0) buf_put(out, tmp, k);
    fclose(f);
    if (!out->p) buf_put(out, "", 0);
    return !out->oom;
}

bool store_remove(const char *rel) {
    long n = store_size(rel);
    char p[300];
    store_path(p, sizeof p, rel);
    plat_writing(true);
    const bool ok = plat_remove_file(p);
    plat_writing(false);
    if (!ok) return false;
    if (n > 0) hx_store.used -= (size_t)n;
    return true;
}

bool store_rename(const char *from, const char *to) {
    char a[300], b[300];
    store_path(a, sizeof a, from);
    store_path(b, sizeof b, to);
    plat_writing(true);
    const bool ok = plat_rename(a, b);
    plat_writing(false);
    return ok;
}

void store_each_line(const char *rel, void (*fn)(void *, const char *, size_t, int), void *ctx) {
    char p[300];
    store_path(p, sizeof p, rel);
    FILE *f = fopen(p, "rb");
    if (!f) return;
    buf_t line = {0};
    char chunk[4096];
    int no = 0;
    for (;;) {
        bool eof = !fgets(chunk, sizeof chunk, f);
        if (!eof) buf_puts(&line, chunk);
        if (!eof && (!line.n || line.p[line.n - 1] != '\n')) continue;
        if (line.n && line.p[line.n - 1] == '\n') line.p[--line.n] = 0;
        if (line.n || !eof) fn(ctx, line.p ? line.p : "", line.n, ++no);
        buf_reset(&line);
        if (eof) break;
    }
    buf_free(&line);
    fclose(f);
}

// ---------------------------------------------------------------- settings
bool settings_load(settings_t *s, const char *file, char *err, size_t errn) {
    memset(s, 0, sizeof *s);
    FILE *f = fopen(file, "rb");
    if (!f) {
        snprintf(err, errn, "can't open the settings file %s", file);
        return false;
    }
    char text[4096];
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    jarena_t a = {0};
    jv_t *r = json_parse(&a, text, n);
    if (!r || r->t != J_OBJ) {
        snprintf(err, errn, "%s is not a JSON object", file);
        jarena_free(&a);
        return false;
    }
#define STR(k, d) snprintf(s->k, sizeof s->k, "%s", jstr(jget(r, #k), d))
#define NUM(k, d) s->k = (int)jnum(jget(r, #k), d)
    STR(name, "Claude-chan");
    STR(host, "127.0.0.1");
    NUM(port, 80);
    STR(path, "/v1/messages");
    STR(api_key, "");
    s->tls = jbool(jget(r, "tls"), false);
    STR(model, "");
    NUM(max_tokens, 8000);
    STR(effort, "");
    s->thinking = jbool(jget(r, "thinking"), true);
    NUM(window, 200000);
    NUM(budget, 150000);
    s->compact_ratio = jnum(jget(r, "compact_ratio"), 0.70);
    NUM(quiet_s, 600);
    NUM(quiet_floor, 4000);
    NUM(tool_steps, 25);
    s->mem_cap = (size_t)jnum(jget(r, "mem_cap"), 1 << 20);
    s->store_cap = (size_t)jnum(jget(r, "store_cap"), 8 << 20);
    STR(character, "");
#undef STR
#undef NUM
    jarena_free(&a);
    if (!s->model[0] || !s->character[0]) {
        snprintf(err, errn, "%s needs \"model\" and \"character\"", file);
        return false;
    }
    if (s->budget > s->window) s->budget = s->window;
    return true;
}
