// The harness core: portable C11, no system calls except through plat.h and stdio.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "plat.h"

// ---- memory, counted against a cap (the unit's budget) ----
typedef struct {
    size_t now, peak, cap;
    unsigned fails;
} hx_mem_t;
extern hx_mem_t hx_mem;
void *hx_alloc(size_t n);
void *hx_realloc(void *p, size_t n);
void hx_free(void *p);
char *hx_strndup(const char *s, size_t n);

// ---- a growing byte buffer, always NUL-terminated ----
typedef struct {
    char *p;
    size_t n, cap;
    bool oom;
} buf_t;
bool buf_put(buf_t *b, const void *p, size_t n);
bool buf_puts(buf_t *b, const char *s);
bool buf_printf(buf_t *b, const char *fmt, ...);
void buf_json_str(buf_t *b, const char *s, size_t n);  // a quoted, escaped JSON string
void buf_reset(buf_t *b);
void buf_free(buf_t *b);

// ---- JSON ----
typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } jtype_t;
typedef struct jv {
    jtype_t t;
    const char *s;  // J_STR: decoded, NUL-terminated
    size_t n;       // J_STR: length; J_ARR / J_OBJ: number of children
    double num;
    bool b;
    const char *key;  // set on members of an object
    struct jv *kid, *next;
} jv_t;
typedef struct jchunk jchunk_t;
typedef struct {
    jchunk_t *head;
} jarena_t;
jv_t *json_parse(jarena_t *a, const char *text, size_t n);  // NULL if malformed
void jarena_free(jarena_t *a);
jv_t *jget(const jv_t *obj, const char *key);
const char *jstr(const jv_t *v, const char *dflt);
double jnum(const jv_t *v, double dflt);
bool jbool(const jv_t *v, bool dflt);

// ---- files, counted against the storage cap ----
typedef struct {
    char root[200];
    size_t used, cap;   // bytes in the data folder, and the most it may hold
    size_t written;     // bytes written since the counter was last read
} store_t;
extern store_t hx_store;
bool store_init(const char *root, size_t cap);
void store_path(char *out, size_t n, const char *rel);
long store_size(const char *rel);  // -1 if missing
bool store_append(const char *rel, const void *p, size_t n);
bool store_write(const char *rel, const void *p, size_t n);  // replaces the file
bool store_read(const char *rel, buf_t *out, size_t max);     // false if missing or too big
bool store_remove(const char *rel);
bool store_rename(const char *from, const char *to);
// A folder's entries (by its full path), at most 64, their count in *n (0 if it can't be read): to free with hx_free.
// On the heap: a listing is 6.6 KB, and a tree walked folder by folder would hold one for each level on the stack
plat_dirent_t *dir_list(const char *path, int *n);
// Calls fn for each line of a file, without its newline; holds one line at a time.
void store_each_line(const char *rel, void (*fn)(void *ctx, const char *line, size_t n, int no), void *ctx);

// ---- settings ----
typedef struct {
    char name[32];        // the girl, e.g. "Claude-chan"
    char host[96];
    int port;
    char path[64];
    bool tls;             // HTTPS
    char api_key[160];    // empty for the local engine
    char model[96];
    int max_tokens;
    bool thinking;
    char effort[16];      // her thinking effort (output_config.effort): low ... max, or "" for her engine's own
    int window;           // the model's context, tokens
    int budget;           // the conversation's ceiling, tokens
    double compact_ratio; // compact at the end of a turn past this share of the budget
    int quiet_s;          // compact after this long quiet (0: never) ...
    int quiet_floor;      // ... if the conversation is longer than this, tokens
    int tool_steps;       // the most model calls in one turn
    size_t mem_cap;
    size_t store_cap;
    char character[200];  // her character prompt, a file
} settings_t;
bool settings_load(settings_t *s, const char *file, char *err, size_t errn);

// ---- an engine: where a request goes, and the model it asks for ----
typedef struct {
    char host[96];
    int port;
    char path[64];
    bool tls;
    char model[96];
} engine_t;

// ---- what the harness shows; the host or the unit supplies it ----
typedef struct {
    void (*text)(const char *s, size_t n);      // her words, as they stream
    void (*thinking)(const char *s, size_t n);  // her reasoning, as it streams
    void (*face)(const char *expression, const char *look);
    void (*tool)(const char *name, const char *summary);
    void (*note)(const char *line);             // the harness's own notes
    void (*stats)(const char *json);            // one line of measurements per request (agent_stats_words: in words)
    void (*sensors)(char *out, size_t n);       // the device's sensors now, in words; NULL where there are none
    // What her face can show (ADR-008): lines "face<TAB>name<TAB>what it shows" and "look<TAB>name", from her face
    // pack; NULL, or no function: the harness's own list
    const char *(*faces)(void);
    // Asks a question on the device's screen (ADR-010): up to four answers to tap, her own choice among them (it
    // stands if nobody answers in time), or no answers for a typed one, open for `seconds`. Returns at once: true
    // with what to tell her in out, or false with why. NULL where there is no screen
    bool (*ask)(const char *question, const char *const *answers, int n, const char *preferred, int seconds, char *out,
                size_t out_size);
    // The last n bytes of her words, as they streamed, were not kept (her engine declined part way): not hers to say
    void (*retract)(size_t n);
    // Her wardrobe (ADR-013): lines "<kind><TAB><name><TAB><what it is>", kind outfit, accessory or makeup, from her
    // face pack. NULL, or no function: none, and no dress tool
    const char *(*wardrobe)(void);
    // Puts on an item of hers as she chose it (item "none": no accessory, or no makeup): true with what to tell her in
    // out, or false with why
    bool (*dress)(const char *kind, const char *item, char *out, size_t out_size);
    // What she wears now, in words
    void (*worn)(char *out, size_t n);
    // The places she can be in on the device's screen (ADR-015): lines "<name><TAB><what it is>". NULL, or no function:
    // none, and no go tool
    const char *(*places)(void);
    // Takes her there: true with what to tell her in out, or false with why
    bool (*go)(const char *place, char *out, size_t out_size);
    // Where she is now, in words
    void (*where)(char *out, size_t n);
    // One picture from the device's camera (ADR-015), given to `picture` as a JPEG. Without permission, puts `asking`, her
    // words, on the screen instead, and gives none. True with what to tell her in out, or false with why. NULL: no camera
    bool (*see)(const char *asking, void (*picture)(void *ctx, const uint8_t *jpeg, size_t size), void *ctx, char *out,
                size_t out_size);
} hx_ui_t;

// ---- the agent ----
typedef struct {
    settings_t set;
    hx_ui_t ui;
    char *system;         // her character prompt, frozen
    int conv;             // the conversation's number
    long tokens;          // the conversation's size at its last request
    int64_t last_active;  // epoch of the last turn
    buf_t pending;        // messages not yet in the transcript, in transcript form
    char face[24], look[16];
    char *tools;          // her tools as JSON, the face tool made from her faces; fixed for the agent's life
    char *faces;          // her faces' text, ours: the names below point into it
    const char *expressions[32], *looks[12];
    int n_expressions, n_looks;
    char *wardrobe;       // her wardrobe's text, ours: the names below point into it
    const char *wear_kind[24], *wear_name[24];
    int n_wear;
    char *places;         // her places' text, ours: the names below point into it
    const char *place_name[24];
    int n_places;
    buf_t picture;        // what she sees, base64: sent with each request of this turn, never kept
    bool silent;          // she chose to let this turn pass without a word (stay_silent)
    char declined[48];    // her engine declined her last request (its category): she is told at her next turn
    // Summing up (ADR-011)
    engine_t held;        // the engine her conversation is held with: another one sums it up first
    size_t counted_bytes; // the request's bytes when her engine last counted `tokens`
    int declines;         // her engine's declines in a row
    bool may_wait;        // a summing up she may do failed: the next one waits for a quiet time
    char summed[200];     // how her last summing up went, for her status
    bool no_display;      // her engine refused thinking.display: it is left out
    char placeholder[120];// a turn that ended without her words: a line in her place, the device's, not kept
} agent_t;
bool agent_open(agent_t *ag, const char *settings_file, const char *data_dir, hx_ui_t ui, char *err, size_t errn);
bool agent_turn(agent_t *ag, const char *user_text);
// After a turn, once what she said is shown: sums her conversation up if it has grown past its threshold. Not part
// of the turn, so her words do not wait for the summary's own request
void agent_after_turn(agent_t *ag);
// Compacts if the conversation has been quiet long enough; returns true if it did.
bool agent_idle(agent_t *ag);
bool agent_compact(agent_t *ag, const char *why);
void conv_rel(int n, char *out, size_t k);  // a conversation's transcript, in her data folder
int agent_quiet_left_s(const agent_t *ag);  // seconds until a quiet compaction, or -1 for none
// A request's measurements (ui.stats' line) in words, for a person: tokens, the cache's share, times, memory
void agent_stats_words(const char *json, char *out, size_t n);
void agent_close(agent_t *ag);

// ---- the parts of the agent, used by agent.c ----
// Her tools as JSON, the face tool made from what her face can show (ui.faces, or the harness's own list); NULL when
// out of memory. Sets ag->faces and the names in it
char *tools_build(agent_t *ag);
// Runs one tool call; writes its result text and says whether it failed.
bool tool_run(agent_t *ag, const char *name, const jv_t *input, buf_t *result);
bool memory_command(const jv_t *in, buf_t *out);
void memory_list(buf_t *out);  // her memory files, one line each
bool recall_search(const char *query, int limit, int skip_conv, buf_t *out);
// Her feelings and mood (mood.c): record one; her mood's band, the face it rests on, and the paragraph she reads
bool feel_record(const jv_t *in, buf_t *out);
const char *mood_band(int64_t now);
const char *mood_expression(int64_t now);
void mood_paragraph(int64_t now, buf_t *out);  // nothing at a quiet band
