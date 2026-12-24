// The agent: her turns, the transcript, requests built for the cache, compaction.
//
// The transcript of a conversation is conv/NNNNNN.jsonl: one message per line, exactly
// as it was sent, each line after the first starting with ','. So the request's
// "messages" array is '[' + the file + the messages not yet in it + ']', streamed from
// storage, and a conversation sent again is the same bytes.
#include "hx.h"
#include "http.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BLOCKS 16
#define TOOL_RESULT_MAX (16 * 1024)

enum { B_NONE, B_TEXT, B_THINK, B_REDACTED, B_TOOL };
typedef struct {
    int type;
    buf_t text;  // text, thinking, redacted data, or the tool call's input JSON
    buf_t sig;
    char id[96], name[48];
} block_t;

typedef struct {
    block_t b[MAX_BLOCKS];
    int nb;
    char stop[32];
    char category[32];      // a refusal's stop_details.category
    int status;             // the HTTP status (0: no answer)
    char etype[40];         // an error's type ("rate_limit_error")
    int retry_after_s;
    bool broke;             // no answer, or it broke off: worth trying again
    long in, cw, cr, out;
    bool have_delta_usage;
    int64_t t0, ttft_ms, total_ms, cpu_ms;
    size_t req_bytes;
    char err[400];
} reply_t;

#define SUM_HEADINGS                                                                                                   \
    "under exactly these four headings:\n"                                                                            \
    "## People\nWho you talked with, and what you know about them.\n"                                                 \
    "## What happened\nWhat was said and done, in order, with anything decided.\n"                                    \
    "## Open threads\nPromises, questions and work still open.\n"                                                     \
    "## Your state\nYour mood, your face, and anything you were in the middle of.\n"                                  \
    "Write these four headings in English exactly as they are, even if you write the rest in another language. "  \
    "Keep facts, names, numbers and wording that matter. Don't call any tools."
static const char COMPACT_PROMPT[] =
    "[device] This conversation is about to be compacted: it will be replaced by your summary of it. "
    "Write the summary now, for yourself, in plain words, " SUM_HEADINGS;
// The same from the conversation's words (ADR-011): no thinking, tool blocks or system messages, on any engine
static const char PLAIN_PROMPT[] =
    "[device] Your conversation has to be summed up before it can go on; here it is in words: what it carried from "
    "before, then what was said (\"Owner:\" is who you talked with, \"You:\" is you, [device] lines are the device). "
    "Write your summary of all of it now, for yourself, in plain words, " SUM_HEADINGS;
static const char *HEADINGS[] = {"## People", "## What happened", "## Open threads", "## Your state"};

static const char STATE[] = "state.json";
static const char CARRY[] = "carry.txt";
static const char CARRY_DECLINED[] = "carry_declined.txt";   // a summary her engine would not take (ADR-011)

static bool mute;  // true while a summary is written: it isn't her talking

void conv_rel(int n, char *out, size_t k) { snprintf(out, k, "conv/%06d.jsonl", n); }

// The transcript's size. Asked many times a turn, and each asking opened the file: kept, as only commit adds to it
static int sized_conv = -1;   // the conversation whose size is kept (-1: none)
static long sized_bytes;

static long conv_size(const agent_t *ag) {
    if (sized_conv != ag->conv) {
        char rel[40];
        conv_rel(ag->conv, rel, sizeof rel);
        const long n = store_size(rel);
        sized_bytes = n < 0 ? 0 : n;
        sized_conv = ag->conv;
    }
    return sized_bytes;
}

static const char *sep(const agent_t *ag) { return (conv_size(ag) > 0 || ag->pending.n) ? "," : ""; }

static void note(agent_t *ag, const char *fmt, ...) {
    char line[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (ag->ui.note) ag->ui.note(line);
}

static void save_state(agent_t *ag) {
    buf_t s = {0};
    buf_printf(&s, "{\"conv\":%d,\"tokens\":%ld,\"bytes\":%zu,\"last_active\":%lld,\"face\":\"%s\",\"look\":\"%s\","
               "\"declines\":%d,\"may_wait\":%s,\"summed\":",
               ag->conv, ag->tokens, ag->counted_bytes, (long long)ag->last_active, ag->face, ag->look,
               ag->declines, ag->may_wait ? "true" : "false");
    buf_json_str(&s, ag->summed, strlen(ag->summed));
    buf_puts(&s, ",\"held\":{\"host\":");
    buf_json_str(&s, ag->held.host, strlen(ag->held.host));
    buf_printf(&s, ",\"port\":%d,\"path\":", ag->held.port);
    buf_json_str(&s, ag->held.path, strlen(ag->held.path));
    buf_printf(&s, ",\"tls\":%s,\"model\":", ag->held.tls ? "true" : "false");
    buf_json_str(&s, ag->held.model, strlen(ag->held.model));
    buf_puts(&s, "}}\n");
    if (!s.oom) store_write(STATE, s.p, s.n);
    buf_free(&s);
}

static void engine_now(const agent_t *ag, engine_t *e) {
    memset(e, 0, sizeof *e);
    snprintf(e->host, sizeof e->host, "%s", ag->set.host);
    e->port = ag->set.port;
    snprintf(e->path, sizeof e->path, "%s", ag->set.path);
    e->tls = ag->set.tls;
    snprintf(e->model, sizeof e->model, "%s", ag->set.model);
}

static bool same_engine(const engine_t *a, const engine_t *b) {
    return !strcmp(a->host, b->host) && a->port == b->port && !strcmp(a->path, b->path) && a->tls == b->tls &&
           !strcmp(a->model, b->model);
}

// The request's fixed front: the model, her character prompt, her tools (a conversation holding tool calls needs them)
static void prefix_build_for(agent_t *ag, buf_t *p, const char *model, bool tools) {
    const settings_t *s = &ag->set;
    buf_puts(p, "{\"model\":");
    buf_json_str(p, model, strlen(model));
    buf_printf(p, ",\"max_tokens\":%d,\"stream\":true", s->max_tokens);
    // Her thinking, summarized where her engine shows it only so (her chat page shows it), at her effort (ADR-011)
    if (s->thinking) buf_printf(p, ",\"thinking\":{\"type\":\"adaptive\"%s}", ag->no_display ? "" : ",\"display\":\"summarized\"");
    if (s->effort[0]) {
        buf_puts(p, ",\"output_config\":{\"effort\":");
        buf_json_str(p, s->effort, strlen(s->effort));
        buf_puts(p, "}");
    }
    // The top-level breakpoint follows the newest message; the explicit one keeps tools + her prompt.
    buf_puts(p, ",\"cache_control\":{\"type\":\"ephemeral\"},\"system\":[{\"type\":\"text\",\"text\":");
    buf_json_str(p, ag->system, strlen(ag->system));
    buf_puts(p, ",\"cache_control\":{\"type\":\"ephemeral\"}}]");
    if (tools) {
        buf_puts(p, ",\"tools\":");
        buf_puts(p, ag->tools);
    }
    buf_puts(p, ",\"messages\":[");
}

static void prefix_build(agent_t *ag, buf_t *p) { prefix_build_for(ag, p, ag->set.model, true); }

// ------------------------------------------------------------ the stream of events
static void block_free(block_t *b) {
    buf_free(&b->text);
    buf_free(&b->sig);
    b->type = B_NONE;
}

static void reply_free(reply_t *r) {
    for (int i = 0; i < MAX_BLOCKS; i++) block_free(&r->b[i]);
}

static void usage(reply_t *r, const jv_t *u) {
    if (!u) return;
    r->in = (long)jnum(jget(u, "input_tokens"), r->in);
    r->cw = (long)jnum(jget(u, "cache_creation_input_tokens"), r->cw);
    r->cr = (long)jnum(jget(u, "cache_read_input_tokens"), r->cr);
    r->out = (long)jnum(jget(u, "output_tokens"), r->out);
}

static void event(agent_t *ag, reply_t *r, const char *data, size_t n) {
    jarena_t a = {0};
    jv_t *e = json_parse(&a, data, n);
    const char *type = jstr(jget(e, "type"), "");
    int idx = (int)jnum(jget(e, "index"), -1);
    block_t *b = (idx >= 0 && idx < MAX_BLOCKS) ? &r->b[idx] : NULL;
    if (!e) {
        snprintf(r->err, sizeof r->err, "an event that isn't JSON: %.80s", data);
    } else if (!strcmp(type, "message_start")) {
        usage(r, jget(jget(e, "message"), "usage"));
    } else if (!strcmp(type, "content_block_start")) {
        if (!b) {
            snprintf(r->err, sizeof r->err, "more than %d content blocks", MAX_BLOCKS);
        } else {
            const jv_t *cb = jget(e, "content_block");
            const char *t = jstr(jget(cb, "type"), "");
            if (idx + 1 > r->nb) r->nb = idx + 1;
            if (!strcmp(t, "text")) b->type = B_TEXT, buf_puts(&b->text, jstr(jget(cb, "text"), ""));
            else if (!strcmp(t, "thinking")) b->type = B_THINK, buf_puts(&b->text, jstr(jget(cb, "thinking"), "")), buf_puts(&b->sig, jstr(jget(cb, "signature"), ""));
            else if (!strcmp(t, "redacted_thinking")) b->type = B_REDACTED, buf_puts(&b->text, jstr(jget(cb, "data"), ""));
            else if (!strcmp(t, "tool_use")) {
                b->type = B_TOOL;
                snprintf(b->id, sizeof b->id, "%s", jstr(jget(cb, "id"), ""));
                snprintf(b->name, sizeof b->name, "%s", jstr(jget(cb, "name"), ""));
            } else snprintf(r->err, sizeof r->err, "a content block the harness doesn't know: %s", t);
        }
    } else if (!strcmp(type, "content_block_delta") && b) {
        const jv_t *d = jget(e, "delta");
        const char *t = jstr(jget(d, "type"), "");
        if (!r->ttft_ms) r->ttft_ms = plat_ms() - r->t0;
        if (!strcmp(t, "text_delta")) {
            const jv_t *s = jget(d, "text");
            if (s && s->t == J_STR) {
                buf_put(&b->text, s->s, s->n);
                if (!mute && ag->ui.text) ag->ui.text(s->s, s->n);
            }
        } else if (!strcmp(t, "thinking_delta")) {
            const jv_t *s = jget(d, "thinking");
            if (s && s->t == J_STR) {
                buf_put(&b->text, s->s, s->n);
                if (!mute && ag->ui.thinking) ag->ui.thinking(s->s, s->n);
            }
        } else if (!strcmp(t, "signature_delta")) {
            buf_puts(&b->sig, jstr(jget(d, "signature"), ""));
        } else if (!strcmp(t, "input_json_delta")) {
            buf_puts(&b->text, jstr(jget(d, "partial_json"), ""));
        }
    } else if (!strcmp(type, "message_delta")) {
        snprintf(r->stop, sizeof r->stop, "%s", jstr(jget(jget(e, "delta"), "stop_reason"), ""));
        snprintf(r->category, sizeof r->category, "%s", jstr(jget(jget(jget(e, "delta"), "stop_details"), "category"), ""));
        usage(r, jget(e, "usage"));
    } else if (!strcmp(type, "error")) {   // part way: overloaded, or its own problem
        snprintf(r->err, sizeof r->err, "her engine stopped part way: %s", jstr(jget(jget(e, "error"), "message"), data));
        r->broke = true;
    }
    jarena_free(&a);
}

// An engine's refusal in words (ADR-011): what it means for her and what to do, then the engine's own message
static void engine_error(reply_t *r, int status, const char *body) {
    jarena_t a = {0};
    const jv_t *e = jget(json_parse(&a, body, strlen(body)), "error");
    snprintf(r->etype, sizeof r->etype, "%s", jstr(jget(e, "type"), ""));
    const char *msg = jstr(jget(e, "message"), body);
    const char *words = status == 401 ? "her engine refused her key: set it on her Her page (Engine key)"
                      : status == 402 ? "her engine's account has no credit"
                      : status == 403 ? "her engine's key may not use this"
                      : status == 404 ? "her engine has no such model, or its URL is wrong"
                      : status == 413 || strstr(msg, "too long") ? "her conversation is too long for her engine"
                      : status == 429 ? "her engine is busy (too many requests)"
                      : status == 529 ? "her engine is overloaded"
                      : status >= 500 ? "her engine had a problem of its own"
                      : status == 400 ? "her engine did not take the request"
                      : status < 0 ? "her engine's answer was not HTTP"
                      : "her engine refused";
    snprintf(r->err, sizeof r->err, "%s (HTTP %d): %.250s", words, status, msg);
    r->broke = status == 429 || status == 500 || status == 504 || status == 529 || status < 0;
    jarena_free(&a);
}

// A refusal's category in words
static const char *declined_why(const char *category) {
    return !strcmp(category, "reasoning_extraction") ? "a request for hidden reasoning"
         : !strcmp(category, "cyber") ? "cybersecurity"
         : !strcmp(category, "bio") ? "biology"
         : !strcmp(category, "frontier_llm") ? "building AI models"
         : !strcmp(category, "general_harms") ? "harm"
         : category[0] ? category : "no reason given";
}

// Sends prefix + a transcript (rel, or none) + tail to engine e, and reads the reply's events.
static bool request_to(agent_t *ag, const engine_t *e, const buf_t *prefix, const char *rel, const buf_t *tail,
                       reply_t *r) {
    memset(r, 0, sizeof *r);
    char path[300] = "";
    long fsize = 0;
    if (rel) {
        store_path(path, sizeof path, rel);
        fsize = store_size(rel);
        if (fsize < 0) fsize = 0;
    }
    r->req_bytes = prefix->n + (size_t)fsize + tail->n + 2;
    // Each engine's own key: the one kept for its host (the unit's), else her settings file's for her engine's host
    // (the computer's harness). A key never goes to another host
    char key[160] = "", secret[120];
    snprintf(secret, sizeof secret, "key:%s", e->host);
    if (!plat_secret(secret, key, sizeof key) && !strcmp(e->host, ag->set.host))
        snprintf(key, sizeof key, "%s", ag->set.api_key);
    char headers[300];
    snprintf(headers, sizeof headers, "anthropic-version: 2023-06-01\r\n%s%s%s", key[0] ? "x-api-key: " : "", key,
             key[0] ? "\r\n" : "");
    // HTTPS checks her engine's certificate against the date: before the clock is set (1970 at start) it would fail
    if (e->tls && plat_epoch() < 1700000000) {
        note(ag, "waiting for the time before reaching her engine (HTTPS needs it)");
        for (int i = 0; i < 60 && plat_epoch() < 1700000000; i++) plat_sleep_ms(1000);
        if (plat_epoch() < 1700000000) {
            snprintf(r->err, sizeof r->err, "the time is not set (no time server answered), so HTTPS can't check her "
                     "engine's certificate");
            return false;
        }
    }
    int64_t cpu0 = plat_cpu_ms();
    r->t0 = plat_ms();
    // The connection and what is read from the transcript to send: 12 KB, on the heap. Her task's stack holds the
    // turn above this and the TLS handshake below it
    struct wire {
        http_t h;
        char chunk[4096];
    } *w = hx_alloc(sizeof *w);
    if (!w) {
        snprintf(r->err, sizeof r->err, "out of memory for the request");
        return false;
    }
    http_t *h = &w->h;
    if (!http_open(h, e->host, e->port, e->tls, e->path, headers, r->req_bytes)) {
        snprintf(r->err, sizeof r->err, "can't reach her engine: %s", plat_tcp_error());
        r->broke = h->sock != -2;
        hx_free(w);
        return false;
    }
    bool ok = http_send(h, prefix->p, prefix->n);
    FILE *f = fsize > 0 ? fopen(path, "rb") : NULL;
    if (f) {
        size_t k;
        while (ok && (k = fread(w->chunk, 1, sizeof w->chunk, f)) > 0) ok = http_send(h, w->chunk, k);
        fclose(f);
    }
    ok = ok && http_send(h, tail->p ? tail->p : "", tail->n) && http_send(h, "]}", 2);
    if (!ok) {
        snprintf(r->err, sizeof r->err, "the request broke off while sending");
        r->broke = true;
        http_close(h);
        hx_free(w);
        return false;
    }
    int status = http_response(h);
    buf_t line = {0}, data = {0};
    r->status = status > 0 ? status : 0;
    r->retry_after_s = h->retry_after_s;
    if (status != 200) {
        http_body(h, &data, 2000);
        engine_error(r, status, data.p ? data.p : "");
    } else {
        while (http_line(h, &line) && !r->err[0]) {
            if (!line.n) {
                if (data.n) event(ag, r, data.p, data.n);
                buf_reset(&data);
            } else if (!strncmp(line.p, "data:", 5)) {
                const char *d = line.p + 5 + (line.p[5] == ' ');
                if (data.n) buf_put(&data, "\n", 1);
                buf_puts(&data, d);
            }
        }
        if (data.n && !r->err[0]) event(ag, r, data.p, data.n);
        if (!r->err[0] && !r->stop[0]) {
            snprintf(r->err, sizeof r->err, "the reply ended before it finished%s", h->failed ? " (timeout or network)" : "");
            r->broke = true;
        }
        if (line.oom || data.oom) snprintf(r->err, sizeof r->err, "out of memory reading the reply");
    }
    buf_free(&line);
    buf_free(&data);
    http_close(h);
    hx_free(w);
    r->total_ms = plat_ms() - r->t0;
    r->cpu_ms = plat_cpu_ms() - cpu0;
    return !r->err[0];
}

// What she sees goes at the end of the last message, which is her tools' results: into the request only, so neither her
// transcript nor her storage has it. Her next requests of the turn carry it again, or she would have seen it only once
static const char MESSAGE_END[] = "]}\n";
static const char SEEN_HEAD[] = ",{\"type\":\"text\",\"text\":\"[device] What you see through the camera:\"},"
                                "{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":\"image/jpeg\",\"data\":\"";
static const char SEEN_END[] = "\"}}]}\n";

static bool with_picture(const agent_t *ag, buf_t *all) {
    const buf_t *p = &ag->pending;
    const size_t end = sizeof MESSAGE_END - 1;
    if (!ag->picture.n || p->n < end || memcmp(p->p + p->n - end, MESSAGE_END, end)) return false;
    buf_put(all, p->p, p->n - end);
    buf_puts(all, SEEN_HEAD);
    buf_put(all, ag->picture.p, ag->picture.n);
    buf_puts(all, SEEN_END);
    if (all->oom) buf_free(all);
    return all->n > 0;
}

// Her turn's request: her engine, her conversation, what is waiting to be added to it
static bool request(agent_t *ag, const buf_t *prefix, reply_t *r) {
    engine_t e;
    engine_now(ag, &e);
    char rel[40];
    conv_rel(ag->conv, rel, sizeof rel);
    buf_t all = {0};
    const bool sees = with_picture(ag, &all);
    const bool ok = request_to(ag, &e, prefix, rel, sees ? &all : &ag->pending, r);
    if (sees) r->req_bytes -= all.n - ag->pending.n;    // a conversation's size is counted without it
    buf_free(&all);
    return ok;
}

static void stats(agent_t *ag, const char *kind, const reply_t *r) {
    long total = r->in + r->cw + r->cr;
    char s[700];
    snprintf(s, sizeof s,
             "{\"t\":%lld,\"kind\":\"%s\",\"conv\":%d,\"stop\":\"%s\",\"req_bytes\":%zu,\"conv_bytes\":%ld,"
             "\"store_used\":%zu,\"written\":%zu,\"mem_now\":%zu,\"mem_peak\":%zu,\"cpu_ms\":%lld,"
             "\"ttft_ms\":%lld,\"total_ms\":%lld,\"input\":%ld,\"cache_write\":%ld,\"cache_read\":%ld,"
             "\"output\":%ld,\"cached\":%.3f}",
             (long long)plat_epoch(), kind, ag->conv, r->stop, r->req_bytes, conv_size(ag), hx_store.used,
             hx_store.written, hx_mem.now, hx_mem.peak, (long long)r->cpu_ms, (long long)r->ttft_ms,
             (long long)r->total_ms, r->in, r->cw, r->cr, r->out, total ? (double)r->cr / total : 0.0);
    if (ag->ui.stats) ag->ui.stats(s);
}

static long stat_of(const char *json, const char *key) {
    char k[40];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(json, k);
    return p ? atol(p + strlen(k)) : 0;
}

void agent_stats_words(const char *json, char *out, size_t n) {
    const long total = stat_of(json, "input") + stat_of(json, "cache_write") + stat_of(json, "cache_read");
    snprintf(out, n, "%ld tokens, %ld%% from the cache, first token %.1f s, all %.1f s, request %ld KB, harness CPU "
             "%ld ms, memory peak %ld KB", total, total ? stat_of(json, "cache_read") * 100 / total : 0,
             stat_of(json, "ttft_ms") / 1000.0, stat_of(json, "total_ms") / 1000.0, stat_of(json, "req_bytes") / 1024,
             stat_of(json, "cpu_ms"), stat_of(json, "mem_peak") / 1024);
}

// ------------------------------------------------------------ the reply as a message
// A tool call's input as her engine wrote it, on one line: a transcript is a message a line, and an engine may spread
// the input over several (a line break in JSON is only ever space between its parts, never inside a string)
static void put_on_one_line(buf_t *m, const char *json) {
    for (;;) {
        const size_t k = strcspn(json, "\r\n");
        buf_put(m, json, k);
        if (!json[k]) return;
        buf_put(m, " ", 1);
        json += k + 1;
    }
}

static bool assistant_json(const reply_t *r, buf_t *m, char *err, size_t errn) {
    buf_puts(m, "{\"role\":\"assistant\",\"content\":[");
    bool first = true;
    for (int i = 0; i < r->nb; i++) {
        const block_t *b = &r->b[i];
        if (b->type == B_NONE || (b->type == B_TEXT && !b->text.n)) continue;  // the API refuses empty text
        if (!first) buf_put(m, ",", 1);
        first = false;
        const char *t = b->text.p ? b->text.p : "";
        if (b->type == B_TEXT) {
            buf_puts(m, "{\"type\":\"text\",\"text\":");
            buf_json_str(m, t, b->text.n);
        } else if (b->type == B_THINK) {
            buf_puts(m, "{\"type\":\"thinking\",\"thinking\":");
            buf_json_str(m, t, b->text.n);
            buf_puts(m, ",\"signature\":");
            buf_json_str(m, b->sig.p ? b->sig.p : "", b->sig.n);
        } else if (b->type == B_REDACTED) {
            buf_puts(m, "{\"type\":\"redacted_thinking\",\"data\":");
            buf_json_str(m, t, b->text.n);
        } else {
            jarena_t a = {0};
            const char *in = b->text.n ? t : "{}";
            jv_t *v = json_parse(&a, in, strlen(in));
            bool obj = v && v->t == J_OBJ;
            jarena_free(&a);
            if (!obj) {
                snprintf(err, errn, "her call to %s came back cut off", b->name);
                return false;
            }
            buf_puts(m, "{\"type\":\"tool_use\",\"id\":");
            buf_json_str(m, b->id, strlen(b->id));
            buf_puts(m, ",\"name\":");
            buf_json_str(m, b->name, strlen(b->name));
            buf_puts(m, ",\"input\":");
            put_on_one_line(m, in);
        }
        buf_put(m, "}", 1);
    }
    if (first) buf_puts(m, "{\"type\":\"text\",\"text\":\"…\"}");  // nothing said; a message can't be empty
    buf_puts(m, "]}");
    return !m->oom;
}

static bool commit(agent_t *ag, const buf_t *assistant) {
    char rel[40];
    conv_rel(ag->conv, rel, sizeof rel);
    buf_t all = {0};
    buf_put(&all, ag->pending.p ? ag->pending.p : "", ag->pending.n);
    buf_puts(&all, sep(ag));
    buf_put(&all, assistant->p, assistant->n);
    buf_put(&all, "\n", 1);
    bool ok = !all.oom && store_append(rel, all.p, all.n);
    if (ok) sized_bytes += (long)all.n;
    else sized_conv = -1;   // how much of it was written is not known: asked again
    buf_free(&all);
    if (ok) buf_reset(&ag->pending);
    return ok;
}

static void run_tools(agent_t *ag, const reply_t *r) {
    buf_puts(&ag->pending, sep(ag));
    buf_puts(&ag->pending, "{\"role\":\"user\",\"content\":[");
    bool first = true;
    for (int i = 0; i < r->nb; i++) {
        const block_t *b = &r->b[i];
        if (b->type != B_TOOL) continue;
        jarena_t a = {0};
        const char *in = b->text.n ? b->text.p : "{}";
        jv_t *v = json_parse(&a, in, strlen(in));
        if (ag->ui.tool) ag->ui.tool(b->name, in);
        buf_t res = {0};
        bool ok = tool_run(ag, b->name, v, &res);
        if (res.n > TOOL_RESULT_MAX) {
            res.n = TOOL_RESULT_MAX;
            while (res.n && (res.p[res.n] & 0xC0) == 0x80) res.n--;  // not inside a character
            res.p[res.n] = 0;
            buf_puts(&res, "\n[cut at 16 KB]");
        }
        jarena_free(&a);
        if (!first) buf_put(&ag->pending, ",", 1);
        first = false;
        buf_puts(&ag->pending, "{\"type\":\"tool_result\",\"tool_use_id\":");
        buf_json_str(&ag->pending, b->id, strlen(b->id));
        buf_puts(&ag->pending, ",\"content\":");
        buf_json_str(&ag->pending, res.p ? res.p : "", res.n);
        if (!ok) buf_puts(&ag->pending, ",\"is_error\":true");
        buf_put(&ag->pending, "}", 1);
        buf_free(&res);
    }
    buf_puts(&ag->pending, "]}\n");
}

static bool has_tool(const reply_t *r) {
    for (int i = 0; i < r->nb; i++)
        if (r->b[i].type == B_TOOL) return true;
    return false;
}

// A transcript that ends in her tool call gets results that say why they did not run
static void results_instead(agent_t *ag, const char *why);

// ------------------------------------------------------------ turns
static buf_t prefix;

static void context_message(agent_t *ag) {
    char when[64];
    plat_local_time(plat_epoch(), when, sizeof when);
    buf_t c = {0};
    const bool first = conv_size(ag) == 0 && ag->pending.n == 0;
    if (first) {
        buf_t carry = {0};
        buf_puts(&c, "[device] A new conversation starts.\n");
        if (store_read(CARRY, &carry, 256 * 1024) && carry.n) {
            buf_put(&c, carry.p, carry.n);
            buf_puts(&c, "\n");
        }
        buf_free(&carry);
        buf_puts(&c, "Your memory files:\n");
        memory_list(&c);
    } else {
        buf_puts(&c, "[device] ");
    }
    buf_printf(&c, "The time: %s.", when);
    if (ag->declined[0]) {   // told without its words (ADR-011)
        buf_printf(&c, " Your engine declined your last request (%s): it is not in this conversation.", ag->declined);
        ag->declined[0] = 0;
    }
    buf_t mood = {0};
    mood_paragraph(plat_epoch(), &mood);
    if (mood.n) {
        buf_puts(&c, " ");
        buf_put(&c, mood.p, mood.n);
    }
    buf_free(&mood);
    buf_puts(&ag->pending, sep(ag));
    // Her [device] lines go as user messages, on any engine: Anthropic's API takes a `system` message only right
    // after a user message, never after her reply, and other engines take none (ADR-011)
    buf_puts(&ag->pending, "{\"role\":\"user\",\"content\":");
    buf_json_str(&ag->pending, c.p, c.n);
    buf_puts(&ag->pending, "}\n");
    buf_free(&c);
}

static long threshold(const agent_t *ag) {
    long a = (long)(ag->set.budget * ag->set.compact_ratio);
    long b = ag->set.window - ag->set.max_tokens - 8192;
    return a < b ? a : b;
}

// Her message, with what the device says first, into what is waiting to be sent
static void begin(agent_t *ag, const char *text) {
    context_message(ag);
    buf_puts(&ag->pending, ",{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":");
    buf_json_str(&ag->pending, text, strlen(text));
    buf_puts(&ag->pending, "}]}\n");
}

// After her conversation was summed up part way through her tools, she carries on in the new one
static void carry_on(agent_t *ag) {
    context_message(ag);
    buf_puts(&ag->pending, ",{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"[device] Your conversation was "
             "summed up while you were using your tools; their last results were not kept. Carry on from your "
             "summary.\"}]}\n");
}

typedef enum { F_OK, F_PASSES, F_USERS, F_DECLINED, F_LONG, F_FORM, F_OUTPUT, F_STORAGE } fail_t;
static fail_t sum_fail;   // why the last summing up she had to do failed
static bool sum_up(agent_t *ag, const char *why, bool must, int start);
static bool fits(const agent_t *ag, size_t more);
static fail_t failure(const reply_t *r);

// What streamed of her words in a request whose reply is not kept: withdrawn from where it shows
static void retract(agent_t *ag, const reply_t *r) {
    size_t streamed = 0;
    for (int i = 0; i < r->nb; i++)
        if (r->b[i].type == B_TEXT) streamed += r->b[i].text.n;
    if (streamed && ag->ui.retract) ag->ui.retract(streamed);
}

// One turn: her message answered and kept, or false with what failed in *why
static bool turn_once(agent_t *ag, const char *text, fail_t *why) {
    hx_store.written = 0;
    ag->silent = false;
    engine_t now;
    engine_now(ag, &now);
    if (conv_size(ag) == 0 && ag->pending.n == 0) ag->held = now;
    // Her engine changed, or her conversation would not fit it with this message: summed up first (ADR-011)
    const bool changed = !same_engine(&now, &ag->held);
    if (changed || !fits(ag, strlen(text) + 4096)) {
        if (!sum_up(ag, changed ? "her engine changed" : "it would not fit her engine", true, 1)) return *why = sum_fail, false;
    }
    size_t keep = ag->pending.n;  // tool results left from a turn that broke off
    bool fresh = conv_size(ag) == 0 && keep == 0;
    begin(ag, text);
    if (ag->pending.oom) {
        note(ag, "out of memory building the message");
        return *why = F_PASSES, false;
    }
    bool done = false, again = false;
    for (int step = 0; step < ag->set.tool_steps && !done; step++) {
        // Her tools' results would not fit: summed up, and she carries on in the new conversation
        if (step > 0 && !fits(ag, 0)) {
            if (!sum_up(ag, "her tools' results would not fit her engine", true, 1)) return *why = sum_fail, false;
            carry_on(ag);
            fresh = true;
        }
        reply_t r;
        buf_t msg = {0};
        char err[200] = "";
        bool ok = request(ag, &prefix, &r);
        // No answer, or one that passes (busy, overloaded, its own problem): her message waits and goes again
        for (int tries = 0; !ok && r.broke && tries < 3; tries++) {
            int wait = r.retry_after_s > 0 ? r.retry_after_s : tries == 0 ? 5 : tries == 1 ? 15 : 45;
            if (wait > 120) wait = 120;
            note(ag, "%s; trying again in %d s", r.err, wait);
            retract(ag, &r);   // a reply that broke off part way: its words come again with the next
            reply_free(&r);
            plat_sleep_ms(wait * 1000);
            ok = request(ag, &prefix, &r);
        }
        stats(ag, step ? "tool_step" : "turn", &r);
        bool declined = false;
        fail_t mine = F_OK;   // her engine answered, but its reply could not be used or kept
        if (ok && !strcmp(r.stop, "refusal")) {
            ok = false, declined = true;
            snprintf(r.err, sizeof r.err, "her engine declined it (%s); it is not kept in her conversation",
                     declined_why(r.category));
        }
        if (ok && !assistant_json(&r, &msg, err, sizeof err))
            ok = false, mine = F_OUTPUT, snprintf(r.err, sizeof r.err, "%s", err);
        if (ok && !commit(ag, &msg)) ok = false, mine = F_STORAGE, snprintf(r.err, sizeof r.err, "storage is full or can't be written");
        buf_free(&msg);
        if (!ok) {
            note(ag, "%s", r.err);
            const fail_t f = declined ? F_DECLINED : mine ? mine : failure(&r);
            retract(ag, &r);
            if (step == 0) {  // her message wasn't answered: take it back, keep what was there before
                ag->pending.n = keep;
                if (ag->pending.p) ag->pending.p[keep] = 0;
            }
            // Her engine won't take thinking.display: left out from now on, and sent once more
            if (!again && !declined && r.status == 400 && strstr(r.err, "display") && !ag->no_display) {
                again = true;
                ag->no_display = true;
                buf_free(&prefix);
                prefix_build(ag, &prefix);
                reply_free(&r);
                if (step == 0) begin(ag, text);
                step--;
                continue;
            }
            // Her engine takes no pictures: she is told, and carries on without it
            if (ag->picture.n && r.status >= 400 && r.status < 500) {
                buf_free(&ag->picture);
                ag->pending.n -= sizeof MESSAGE_END - 1;
                buf_puts(&ag->pending, ",{\"type\":\"text\",\"text\":\"[device] Your engine did not take the picture: you did "
                         "not see it.\"}]}\n");
                reply_free(&r);
                step--;
                continue;
            }
            // Too long, or a form her engine can't read: summed up, and sent once more
            if (!again && (f == F_LONG || f == F_FORM)) {
                again = true;
                const bool ready = sum_up(ag, f == F_LONG ? "her engine says it is too long"
                                                          : "her engine can't read its form", true, 2);
                reply_free(&r);
                if (!ready) return *why = sum_fail, false;
                if (step == 0) begin(ag, text);
                else carry_on(ag);
                fresh = true;
                step--;
                continue;
            }
            if (declined) {   // what was declined is not sent again: her tools' waiting results go as errors instead
                buf_reset(&ag->pending);
                results_instead(ag, "Declined by your engine's safety check: this result was not sent.");
                snprintf(ag->declined, sizeof ag->declined, "%s", declined_why(r.category));
                ag->declines++;
                if (conv_size(ag) > 0 && ag->declines >= 2) {
                    // Two in a row: the conversation, not the message, is what is declined
                    if (sum_up(ag, "her engine declined two messages in a row", true, 2)) ag->declines = 2;
                } else if (conv_size(ag) == 0 && ag->declines >= 3) {
                    buf_t c = {0};
                    if (store_read(CARRY, &c, 256 * 1024) && c.n) {
                        if (store_write(CARRY_DECLINED, c.p, c.n)) store_remove(CARRY);
                        note(ag, "her engine declined even the start of a new conversation: she starts again without "
                                 "her summary (kept in %s)", CARRY_DECLINED);
                    } else {
                        note(ag, "her engine declines a new conversation with nothing carried over: her memory files or "
                                 "her character are what it declines");
                    }
                    buf_free(&c);
                }
                save_state(ag);
            }
            reply_free(&r);
            *why = f;
            return false;
        }
        ag->declines = 0;
        ag->tokens = r.in + r.cw + r.cr + r.out;
        ag->counted_bytes = r.req_bytes;
        if (fresh) store_remove(CARRY), fresh = false;
        if (!strcmp(r.stop, "tool_use") && has_tool(&r)) run_tools(ag, &r), done = ag->silent;  // her receipt goes next time
        else done = true;
        if (!strcmp(r.stop, "max_tokens")) note(ag, "her reply hit max_tokens and was cut off");
        reply_free(&r);
    }
    if (!done) note(ag, "stopped after %d steps; her tool results go with the next message", ag->set.tool_steps);
    // Kept once a turn: a turn cut before this leaves the count of an earlier request, which only makes her
    // conversation look longer than it is (estimate)
    ag->last_active = plat_epoch();
    save_state(ag);
    return true;
}

void agent_after_turn(agent_t *ag) {
    if (!ag->may_wait && ag->tokens >= threshold(ag)) agent_compact(ag, "size");
}

// When her engine gives nothing usable (ADR-011), two tiers. First her engine answers without what failed: a device
// line says what happened, she answers it in her own words, and that is kept, so she knows. If that fails too, or her
// engine can't be used at all, a line in her place, the device's: shown, never kept as hers.
bool agent_turn(agent_t *ag, const char *text) {
    static bool inner;   // the first tier's own turn gets no first tier
    ag->placeholder[0] = 0;
    fail_t why = F_OK;
    const bool answered = turn_once(ag, text, &why);
    buf_free(&ag->picture);     // seen in this turn only
    if (answered) return true;
    if (inner) return false;
    if (why == F_DECLINED || why == F_OUTPUT) {
        char line[400];
        if (why == F_DECLINED)
            snprintf(line, sizeof line, "[device] Your engine's safety check declined the last message to you (%s), so "
                     "you never saw it and it is not in this conversation. Say so in a few words, in your own way, "
                     "without guessing what it said.", ag->declined[0] ? ag->declined : "no reason given");
        else
            snprintf(line, sizeof line, "[device] Your engine's reply to the last message to you could not be used, so "
                     "neither is in this conversation. Say in a few words, in your own way, that you lost it, and ask "
                     "them to say it again.");
        char told[48];
        snprintf(told, sizeof told, "%s", ag->declined);
        ag->declined[0] = 0;   // this line tells her
        note(ag, "her engine answers without it");
        inner = true;
        fail_t again = F_OK;
        bool ok = turn_once(ag, line, &again);
        inner = false;
        if (ok) return false;   // answered in her words; her message itself was not
        if (!ag->declined[0]) snprintf(ag->declined, sizeof ag->declined, "%s", told);
        why = again;
    }
    const char *say = why == F_DECLINED  ? "I can't answer that one."
                    : why == F_OUTPUT    ? "Sorry, I lost my answer. Could you say it again?"
                    : why == F_PASSES    ? "I can't think right now: my engine isn't answering."
                    : why == F_USERS     ? "I can't reach my engine: please check my settings."
                    : why == F_STORAGE   ? "My storage is full, so I can't keep our conversation."
                                         : "Sorry, I can't answer right now.";
    snprintf(ag->placeholder, sizeof ag->placeholder, "%s", say);
    return false;
}

// ------------------------------------------------------------ compaction
// The last owner message and her words after it, from the transcript.
typedef struct {
    buf_t *said, *reply;
} exchange_t;

static void exchange_line(void *ctx, const char *s, size_t n, int no) {
    exchange_t *x = ctx;
    (void)no;
    if (n && *s == ',') s++, n--;
    jarena_t a = {0};
    jv_t *m = json_parse(&a, s, n);
    const char *role = jstr(jget(m, "role"), "");
    bool user = !strcmp(role, "user"), her = !strcmp(role, "assistant");
    const jv_t *c = jget(m, "content");
    bool user_text = false;
    for (const jv_t *b = c && c->t == J_ARR ? c->kid : NULL; b; b = b->next) {
        if (strcmp(jstr(jget(b, "type"), ""), "text")) continue;
        if (user && !user_text) buf_reset(x->said), buf_reset(x->reply), user_text = true;
        buf_t *to = user ? x->said : her ? x->reply : NULL;
        if (to) {
            if (to->n) buf_puts(to, " ");
            buf_puts(to, jstr(jget(b, "text"), ""));
        }
    }
    jarena_free(&a);
}

static void last_exchange(int conv, buf_t *said, buf_t *reply) {
    char rel[40];
    conv_rel(conv, rel, sizeof rel);
    exchange_t x = {said, reply};
    store_each_line(rel, exchange_line, &x);
}

// ------------------------------------------------------------ summing up (ADR-011)
// Her conversation in words: its first message (what it carried from before) whole in head, the rest in body, one
// line each, cut short; her talk, the owner's words and hers alone, in talk. No thinking, tool blocks or system roles.
typedef struct {
    buf_t *head, *body, *talk;
    bool first_seen;
} plain_t;

static size_t utf8_cut(const char *s, size_t n, size_t max) {
    if (n <= max) return n;
    while (max && (s[max] & 0xC0) == 0x80) max--;   // not inside a character
    return max;
}

static void plain_put(buf_t *to, const char *who, const char *s, size_t n, size_t max) {
    size_t k = utf8_cut(s, n, max);
    buf_puts(to, who);
    for (size_t i = 0; i < k; i++) buf_put(to, s[i] == '\n' ? " " : s + i, 1);   // a line each
    if (k < n) buf_puts(to, " [...]");
    buf_puts(to, "\n");
}

static void plain_line(void *ctx, const char *s, size_t n, int no) {
    plain_t *x = ctx;
    (void)no;
    if (n && *s == ',') s++, n--;
    jarena_t a = {0};
    jv_t *m = json_parse(&a, s, n);
    const char *role = jstr(jget(m, "role"), "");
    const jv_t *c = jget(m, "content");
    const bool first = !x->first_seen;
    x->first_seen = true;
    if (c && c->t == J_STR) {   // a [device] line, as a system message or a user one
        if (first) buf_put(x->head, c->s, c->n);
        else plain_put(x->body, "", c->s, c->n, 400);
    }
    for (const jv_t *b = c && c->t == J_ARR ? c->kid : NULL; b; b = b->next) {
        const char *type = jstr(jget(b, "type"), "");
        const jv_t *t = jget(b, "text");
        if (!strcmp(type, "text") && t && t->t == J_STR) {
            const bool user = !strcmp(role, "user");
            const bool device = t->n >= 8 && !strncmp(t->s, "[device]", 8);
            if (first && device) {
                buf_put(x->head, t->s, t->n);
                continue;
            }
            plain_put(x->body, device ? "" : user ? "Owner: " : "You: ", t->s, t->n, device ? 400 : 4000);
            if (!device) plain_put(x->talk, user ? "Owner: " : "You: ", t->s, t->n, 4000);
        } else if (!strcmp(type, "tool_use")) {
            buf_t in = {0};
            const char *name = jstr(jget(b, "name"), "");
            buf_printf(&in, "(you used %s) ", name);
            plain_put(x->body, in.p ? in.p : "", "", 0, 0);
            buf_free(&in);
        } else if (!strcmp(type, "tool_result")) {
            const jv_t *r = jget(b, "content");
            if (r && r->t == J_STR) plain_put(x->body, "(its result) ", r->s, r->n, 300);
        }
    }
    jarena_free(&a);
}

static void plain_of(agent_t *ag, buf_t *head, buf_t *body, buf_t *talk) {
    char rel[40];
    conv_rel(ag->conv, rel, sizeof rel);
    plain_t x = {head, body, talk, false};
    store_each_line(rel, plain_line, &x);
}

// What a conversation's first message carried from before: the summary between its first line and her memory list
static void carried(const buf_t *head, buf_t *out) {
    static const char START[] = "A new conversation starts.\n", MEMS[] = "Your memory files:";
    const char *s = head->p ? strstr(head->p, START) : NULL;
    if (!s) return;
    s += strlen(START);
    const char *e = strstr(s, MEMS);
    size_t n = e ? (size_t)(e - s) : strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == ' ')) n--;
    buf_put(out, s, n);
}

// The newest whole lines of `from` that fit in max bytes
static void newest_lines(const buf_t *from, size_t max, buf_t *out) {
    if (!from->n) return;
    size_t at = from->n > max ? from->n - max : 0;
    if (at) {
        const char *nl = memchr(from->p + at, '\n', from->n - at);
        at = nl ? (size_t)(nl - from->p) + 1 : from->n;
    }
    buf_put(out, from->p + at, from->n - at);
}

// A conversation's size in tokens, as her engine last counted it plus what was added since, or until it has counted,
// from its bytes on the safe side (two bytes a token: fewer than any text takes)
static long estimate(const agent_t *ag, size_t bytes) {
    if (ag->tokens > 0 && ag->counted_bytes > 0 && bytes >= ag->counted_bytes)
        return ag->tokens + (long)((bytes - ag->counted_bytes) / 2);
    return (long)(bytes / 2);
}

// Whether her next request, with `more` bytes still to come, fits her window with room for her reply
static bool fits(const agent_t *ag, size_t more) {
    size_t bytes = prefix.n + (size_t)conv_size(ag) + ag->pending.n + more + 2;
    return estimate(ag, bytes) + ag->set.max_tokens + 8192 <= ag->set.window;
}

// A summary is held to an eighth of her window, so a new conversation starts well inside any engine's
static long summary_cap(const agent_t *ag) { return ag->set.window / 8; }

// The words she is asked to keep it under, at two tokens a word: the cap, and no more than half of what her engine's
// reply can hold (max_tokens, which her thinking shares), or a long summary would be cut off and count as none
static long summary_words(const agent_t *ag) {
    const long cap = summary_cap(ag), reply = ag->set.max_tokens / 2;
    return (cap < reply ? cap : reply) / 2;
}

// What a failed request means (ADR-011): it passes, it is the user's, declined, too long, or a form it can't read
static fail_t failure(const reply_t *r) {
    if (!strcmp(r->stop, "refusal")) return F_DECLINED;
    if (r->broke) return F_PASSES;
    if (r->status == 413 || strstr(r->err, "too long")) return F_LONG;
    if (r->status == 400 && (strstr(r->err, "thinking") || strstr(r->err, "signature") || strstr(r->err, "'system'") ||
                             strstr(r->err, "role system") || strstr(r->err, "system role")))
        return F_FORM;
    return F_USERS;   // 401-404, another 400, an untrusted certificate, the clock: her chat says what
}

// One try: 1 her engine on the conversation as it is; 2 her engine on its words; 3 the engine that held it, on it as
// it is. The summary into sum, or what failed in why.
static fail_t sum_try(agent_t *ag, int how, buf_t *sum, char *why, size_t wn) {
    engine_t e;
    if (how == 3) e = ag->held;
    else engine_now(ag, &e);
    buf_t pre = {0}, tail = {0};
    char rel[40];
    conv_rel(ag->conv, rel, sizeof rel);
    const long cap = summary_cap(ag);
    if (how == 2) {
        prefix_build_for(ag, &pre, e.model, false);
        buf_t head = {0}, body = {0}, talk = {0}, text = {0}, fit = {0};
        plain_of(ag, &head, &body, &talk);
        // What fits: her window, less her reply, a margin, her prompt and what it carried (two bytes a token)
        long room = ag->set.window - ag->set.max_tokens - 8192 - (long)(pre.n / 2) - (long)(head.n / 2) - 1024;
        size_t max = room > 0 ? (size_t)room * 2 : 0;
        buf_puts(&text, PLAIN_PROMPT);
        buf_printf(&text, " Keep it under %ld words.\n\n", summary_words(ag));
        buf_put(&text, head.p ? head.p : "", head.n);
        buf_puts(&text, "\n\n");
        if (body.n > max) {
            buf_puts(&text, "(the earlier part of the conversation does not fit here and is left out)\n");
            newest_lines(&body, max, &fit);
            buf_put(&text, fit.p ? fit.p : "", fit.n);
        } else {
            buf_put(&text, body.p ? body.p : "", body.n);
        }
        buf_puts(&tail, "{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":");
        buf_json_str(&tail, text.p ? text.p : "", text.n);
        buf_puts(&tail, "}]}");
        buf_free(&head), buf_free(&body), buf_free(&talk), buf_free(&text), buf_free(&fit);
    } else {
        prefix_build_for(ag, &pre, e.model, true);
        buf_put(&tail, ag->pending.p ? ag->pending.p : "", ag->pending.n);   // her tools' waiting results go first
        buf_puts(&tail, ",{\"role\":\"user\",\"content\":");
        buf_t prompt = {0};
        buf_printf(&prompt, "%s Keep it under %ld words.", COMPACT_PROMPT, summary_words(ag));
        buf_json_str(&tail, prompt.p ? prompt.p : "", prompt.n);
        buf_free(&prompt);
        buf_puts(&tail, "}\n");
    }
    if (pre.oom || tail.oom) {
        snprintf(why, wn, "out of memory");
        buf_free(&pre), buf_free(&tail);
        return F_USERS;
    }
    reply_t r;
    mute = true;
    bool ok = request_to(ag, &e, &pre, how == 2 ? NULL : rel, &tail, &r);
    mute = false;
    stats(ag, how == 1 ? "compact" : how == 2 ? "compact_words" : "compact_held", &r);
    buf_free(&pre), buf_free(&tail);
    fail_t f = F_OK;
    if (!ok) {
        f = failure(&r);
        snprintf(why, wn, "%s", r.err);
    } else if (!strcmp(r.stop, "refusal")) {
        f = F_DECLINED;
        snprintf(why, wn, "declined (%s)", declined_why(r.category));
    } else {
        for (int i = 0; i < r.nb; i++)
            if (r.b[i].type == B_TEXT && r.b[i].text.n) buf_put(sum, r.b[i].text.p, r.b[i].text.n);
        if (strcmp(r.stop, "end_turn")) snprintf(why, wn, "it stopped with %s", r.stop);
        else if (has_tool(&r)) snprintf(why, wn, "it called a tool");
        else if ((long)(sum->n / 2) > cap) snprintf(why, wn, "it is longer than %ld tokens", cap);
        for (int i = 0; !why[0] && i < 4; i++)
            if (!sum->p || !strstr(sum->p, HEADINGS[i]))
                snprintf(why, wn, "it has no \"%s\" (it began: %.*s)", HEADINGS[i],
                         (int)utf8_cut(sum->p ? sum->p : "", sum->n, 90), sum->p ? sum->p : "");
        if (why[0]) f = F_OUTPUT;
    }
    reply_free(&r);
    return f;
}

// A new conversation, carrying `carry`: written beside and put in place first, the conversation's number moved after
// (a restart between them finds the old conversation whole, and sums it up again)
static bool new_conversation(agent_t *ag, const buf_t *carry, const char *how) {
    if (carry->oom || !store_write(CARRY, carry->p, carry->n)) {
        note(ag, "her storage is full or can't be written: the summary can't be kept, and the conversation goes on");
        return false;
    }
    char when[64];
    plat_local_time(plat_epoch(), when, sizeof when);
    snprintf(ag->summed, sizeof ag->summed, "conversation %d %s, %s", ag->conv, how, when);
    note(ag, "conversation %d -> %d: %s", ag->conv, ag->conv + 1, how);
    ag->conv++;
    ag->tokens = 0;
    ag->counted_bytes = 0;
    buf_reset(&ag->pending);  // tool results of the old conversation don't belong to the new one
    engine_now(ag, &ag->held);
    ag->declines = 0;
    ag->may_wait = false;
    save_state(ag);
    return true;
}

// Sums up her conversation and starts a new one (ADR-011). One she may (quiet, asked, past her soft threshold): her
// engine on the conversation as it is, and a failure leaves it as it is. One she must (it would not fit, her engine
// says it is too long or can't read it, her engine changed, it keeps being declined): a ladder that always ends; it
// stops only where her engine itself can't be used (no answer, her key), as then no turn could run either.
static bool sum_up(agent_t *ag, const char *why, bool must, int start) {
    if (conv_size(ag) == 0) return true;
    engine_t now;
    engine_now(ag, &now);
    const bool changed = !same_engine(&now, &ag->held);
    int plan[5], n = 0;
    if (!must) plan[n++] = 1;
    else if (changed) plan[n++] = 3, plan[n++] = 2, plan[n++] = 2;
    else {
        if (start == 1) plan[n++] = 1, plan[n++] = 1;   // the second only after a bad summary
        plan[n++] = 2, plan[n++] = 2;
    }
    note(ag, "summing up conversation %d (%s, %ld tokens)", ag->conv, why, ag->tokens);
    fail_t last = F_OK;
    for (int i = 0; i < n; i++) {
        if (i > 0 && plan[i] == plan[i - 1] && last != F_OUTPUT) continue;   // the same step again: a bad summary only
        buf_t sum = {0};
        char err[300] = "";
        last = sum_try(ag, plan[i], &sum, err, sizeof err);
        const char *who = plan[i] == 3 ? "her previous engine" : plan[i] == 2 ? "her engine, from its words," : "her engine";
        if (last == F_OK) {
            buf_t said = {0}, reply = {0}, carry = {0};
            last_exchange(ag->conv, &said, &reply);
            buf_printf(&carry, "It continues conversation %d, which was summed up; your summary of it:\n\n", ag->conv);
            buf_put(&carry, sum.p, sum.n);
            if (said.n || reply.n) {
                buf_puts(&carry, "\n\nIts last exchange, word for word:\nOwner: ");
                buf_puts(&carry, said.p ? said.p : "");
                buf_puts(&carry, "\nYou: ");
                buf_puts(&carry, reply.p ? reply.p : "");
            }
            char how[120];
            snprintf(how, sizeof how, "summed up by %s", plan[i] == 3 ? "her previous engine"
                                                         : plan[i] == 2 ? "her engine from its words" : "her own words");
            bool ok = new_conversation(ag, &carry, how);
            if (!ok) sum_fail = F_STORAGE;
            buf_free(&sum), buf_free(&said), buf_free(&reply), buf_free(&carry);
            return ok;
        }
        buf_free(&sum);
        note(ag, "%s could not sum it up: %s", who, err);
        if (!must) {
            ag->may_wait = true;   // the next one waits for a quiet time, not every turn
            save_state(ag);
            note(ag, "the conversation goes on as it is");
            sum_fail = last;
            return false;
        }
        if (plan[i] != 3 && (last == F_PASSES || last == F_USERS)) {
            note(ag, "she sums it up before her next message, once her engine can be used");
            sum_fail = last;
            return false;
        }
    }
    // No engine: what it carried, her last exchanges word for word, and where the rest is. Always ends.
    buf_t head = {0}, body = {0}, talk = {0}, before = {0}, carry = {0};
    plain_of(ag, &head, &body, &talk);
    carried(&head, &before);
    const size_t cap = (size_t)summary_cap(ag) * 2;
    buf_printf(&carry, "It continues conversation %d, which could not be summed up: its transcript is on your storage, "
               "and recall finds it.", ag->conv);
    if (before.n) {
        buf_puts(&carry, "\n\nWhat it carried from before:\n");
        buf_put(&carry, before.p, utf8_cut(before.p, before.n, cap / 2));
    }
    buf_puts(&carry, "\n\nIts last exchanges, word for word:\n");
    newest_lines(&talk, cap > carry.n ? cap - carry.n : 0, &carry);
    bool ok = new_conversation(ag, &carry, "could not be summed up: carried what it carried and its last exchanges");
    if (!ok) sum_fail = F_STORAGE;
    buf_free(&head), buf_free(&body), buf_free(&talk), buf_free(&before), buf_free(&carry);
    return ok;
}

bool agent_compact(agent_t *ag, const char *why) { return sum_up(ag, why, false, 1); }

int agent_quiet_left_s(const agent_t *ag) {
    if (ag->set.quiet_s <= 0 || conv_size(ag) == 0 || ag->tokens < ag->set.quiet_floor) return -1;
    long left = ag->set.quiet_s - (long)(plat_epoch() - ag->last_active);
    return left < 0 ? 0 : (int)left;
}

bool agent_idle(agent_t *ag) {
    if (agent_quiet_left_s(ag) != 0) return false;
    ag->may_wait = false;
    if (agent_compact(ag, "quiet")) return true;
    // It failed (no engine, or a summary refused): the next try waits for another quiet time, not a moment
    ag->last_active = plat_epoch();
    save_state(ag);
    return false;
}

// ------------------------------------------------------------ open, close
// A transcript that ends in her tool call (the harness stopped before its result was kept) gets results that say so.
static void keep_line(void *ctx, const char *s, size_t n, int no) {
    buf_t *last = ctx;
    (void)no;
    buf_reset(last);
    buf_put(last, s, n);
}

static void results_instead(agent_t *ag, const char *why) {
    char rel[40];
    conv_rel(ag->conv, rel, sizeof rel);
    buf_t tail = {0};
    store_each_line(rel, keep_line, &tail);
    if (!tail.n) {
        buf_free(&tail);
        return;
    }
    const char *last = tail.p + (tail.p[0] == ',');
    jarena_t a = {0};
    jv_t *m = json_parse(&a, last, strlen(last));
    if (m && !strcmp(jstr(jget(m, "role"), ""), "assistant")) {
        bool any = false;
        const jv_t *c = jget(m, "content");
        for (const jv_t *b = c ? c->kid : NULL; b; b = b->next) {
            if (strcmp(jstr(jget(b, "type"), ""), "tool_use")) continue;
            if (!any) buf_puts(&ag->pending, ",{\"role\":\"user\",\"content\":[");
            else buf_put(&ag->pending, ",", 1);
            any = true;
            const char *id = jstr(jget(b, "id"), "");
            buf_puts(&ag->pending, "{\"type\":\"tool_result\",\"tool_use_id\":");
            buf_json_str(&ag->pending, id, strlen(id));
            buf_puts(&ag->pending, ",\"content\":");
            buf_json_str(&ag->pending, why, strlen(why));
            buf_puts(&ag->pending, ",\"is_error\":true}");
        }
        if (any) buf_puts(&ag->pending, "]}\n");
    }
    jarena_free(&a);
    buf_free(&tail);
}

static bool open_agent(agent_t *ag, const char *settings_file, const char *data_dir, hx_ui_t ui, char *err, size_t errn);

bool agent_open(agent_t *ag, const char *settings_file, const char *data_dir, hx_ui_t ui, char *err, size_t errn) {
    if (open_agent(ag, settings_file, data_dir, ui, err, errn)) return true;
    agent_close(ag);   // what it had made before it failed (it is tried again at each message until it opens)
    return false;
}

static bool open_agent(agent_t *ag, const char *settings_file, const char *data_dir, hx_ui_t ui, char *err, size_t errn) {
    memset(ag, 0, sizeof *ag);
    ag->ui = ui;
    sized_conv = -1;
    ag->tools = tools_build(ag);
    if (!ag->tools) {
        snprintf(err, errn, "out of memory for her tools");
        return false;
    }
    if (!settings_load(&ag->set, settings_file, err, errn)) return false;
    // her character file is relative to the settings file's folder
    char cpath[400];
    const char *slash = strrchr(settings_file, '/');
    const char *bslash = strrchr(settings_file, '\\');
    if (bslash > slash) slash = bslash;
    snprintf(cpath, sizeof cpath, "%.*s%s", slash ? (int)(slash - settings_file + 1) : 0, settings_file, ag->set.character);
    FILE *f = fopen(cpath, "rb");
    if (!f) {
        snprintf(err, errn, "can't open her character prompt %s", cpath);
        return false;
    }
    buf_t sys = {0};
    char chunk[4096];
    size_t k;
    while ((k = fread(chunk, 1, sizeof chunk, f)) > 0) buf_put(&sys, chunk, k);
    fclose(f);
    hx_mem.cap = ag->set.mem_cap;
    ag->system = sys.p;  // owned for the agent's life
    if (!store_init(data_dir, ag->set.store_cap)) {
        snprintf(err, errn, "can't use the data folder %s", data_dir);
        return false;
    }
    ag->conv = 1;
    snprintf(ag->face, sizeof ag->face, "neutral");
    snprintf(ag->look, sizeof ag->look, "centre");
    buf_t st = {0};
    if (store_read(STATE, &st, 4096)) {
        jarena_t a = {0};
        jv_t *s = json_parse(&a, st.p, st.n);
        ag->conv = (int)jnum(jget(s, "conv"), 1);
        ag->tokens = (long)jnum(jget(s, "tokens"), 0);
        ag->last_active = (int64_t)jnum(jget(s, "last_active"), 0);
        snprintf(ag->face, sizeof ag->face, "%s", jstr(jget(s, "face"), "neutral"));
        snprintf(ag->look, sizeof ag->look, "%s", jstr(jget(s, "look"), "centre"));
        ag->counted_bytes = (size_t)jnum(jget(s, "bytes"), 0);
        ag->declines = (int)jnum(jget(s, "declines"), 0);
        ag->may_wait = jbool(jget(s, "may_wait"), false);
        snprintf(ag->summed, sizeof ag->summed, "%s", jstr(jget(s, "summed"), ""));
        const jv_t *h = jget(s, "held");
        if (h) {
            snprintf(ag->held.host, sizeof ag->held.host, "%s", jstr(jget(h, "host"), ""));
            ag->held.port = (int)jnum(jget(h, "port"), 0);
            snprintf(ag->held.path, sizeof ag->held.path, "%s", jstr(jget(h, "path"), ""));
            ag->held.tls = jbool(jget(h, "tls"), false);
            snprintf(ag->held.model, sizeof ag->held.model, "%s", jstr(jget(h, "model"), ""));
        }
        jarena_free(&a);
    }
    buf_free(&st);
    if (!ag->held.host[0]) engine_now(ag, &ag->held);   // a state from before ADR-011: held with the engine it has
    prefix_build(ag, &prefix);
    // A count from before ADR-011 has no bytes: it was made of about all the conversation holds now
    if (ag->tokens > 0 && !ag->counted_bytes) ag->counted_bytes = prefix.n + (size_t)conv_size(ag);
    if (prefix.oom) {
        snprintf(err, errn, "out of memory for the request's fixed front");
        return false;
    }
    results_instead(ag, "The device restarted before this call's result was kept, so whether it ran is not known. "
                        "Check before you do it again.");
    note(ag, "%s on %s at %s:%d; conversation %d, %ld tokens; storage %zu of %zu KB", ag->set.name, ag->set.model,
         ag->set.host, ag->set.port, ag->conv, ag->tokens, hx_store.used / 1024, hx_store.cap / 1024);
    return true;
}

void agent_close(agent_t *ag) {
    buf_free(&prefix);
    buf_free(&ag->pending);
    buf_free(&ag->picture);
    hx_free(ag->system);
    ag->system = NULL;
    hx_free(ag->tools);
    hx_free(ag->faces);
    hx_free(ag->wardrobe);
    hx_free(ag->places);
    ag->tools = ag->faces = ag->wardrobe = ag->places = NULL;
}
