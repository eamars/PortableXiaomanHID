#include "her.h"
#include "shared_cfg.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "events.h"
#include "esp_netif_types.h"
#include "her_face.h"
#include "face_pack.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hx.h"
#include "plat.h"
#include "plat_esp.h"
#include "questions.h"
#include "esp_system.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "rtt.h"
#include "nvs.h"
#include "wifi.h"

#define STOP_WAIT_MS 2000   // the most a restart or power off waits for her storage (ADR-010)
#define TAG "Her"

#define SHARED_DATA "data"             // before characters had their own: one folder for whoever she was
#define PATH_LEN 160
#define CHAT_BYTES (48 * 1024)
#define INBOX 4
#define TASK_STACK (32 * 1024)
#define LOOK_HOLD_MS 4000
#define MOOD_EVERY_S 60
#define NVS_NAMESPACE "her"
#define NVS_ON "on"

static const her_device_t *dev;
static char settings_path[PATH_LEN];
static agent_t ag;
static bool ready;            // her harness is open
static volatile bool busy;
static volatile uint32_t messages;
static volatile bool opened;   // she was opened, or it was tried
static volatile bool trouble;  // her engine did not answer the last time, or she could not be opened
static QueueHandle_t inbox;
static volatile bool on = true;   // her agent answers (false: another agent drives the unit; ADR-008)
static uint32_t events_from;      // the first of her events she has not been told of

// Something happened to her (ADR-005, ADR-008): a mark in her inbox, one at a time. What follows it goes in the same
// turn: events gather until none has come for EVENT_QUIET_MS, and no longer than EVENT_GATHER_MS after the first
#define EVENT_QUIET_MS 700
#define EVENT_GATHER_MS 3000
static char event_mark;

// When each message in her inbox came, in order, for her round trip (ADR-012)
static int64_t sent_at[INBOX + 1];
static uint32_t sent_in, sent_out;
static portMUX_TYPE sent_lock = portMUX_INITIALIZER_UNLOCKED;

static int64_t sent_take(void) {
    int64_t at = 0;
    taskENTER_CRITICAL(&sent_lock);
    if (sent_out != sent_in) {
        at = sent_at[sent_out++ % (INBOX + 1)];
    }
    taskEXIT_CRITICAL(&sent_lock);
    return at;
}
static volatile bool event_queued;

static void event_arrived(void) {
    if (inbox == NULL || event_queued) {
        return;
    }
    event_queued = true;
    char *mark = &event_mark;
    if (xQueueSend(inbox, &mark, 0) != pdTRUE) {
        event_queued = false;
    }
}
static SemaphoreHandle_t chat_lock;
static char *chat;            // the chat as text, a ring of CHAT_BYTES
static size_t chat_start, chat_end;   // positions of the oldest kept byte and the next one
static volatile int mode;     // 0 between lines, 1 her thinking, 2 her words
static char *words;           // her words in this turn, for the bubble
static size_t words_n, words_cap;

// ------------------------------------------------------------ the chat, as text
static void chat_put(const char *s, size_t n) {
    xSemaphoreTake(chat_lock, portMAX_DELAY);
    for (size_t i = 0; i < n; i++) {
        chat[chat_end % CHAT_BYTES] = s[i];
        chat_end++;
    }
    if (chat_end - chat_start > CHAT_BYTES) {
        chat_start = chat_end - CHAT_BYTES;
    }
    xSemaphoreGive(chat_lock);
}

static void chat_puts(const char *s) {
    chat_put(s, strlen(s));
}

static void chat_line(const char *fmt, ...) {
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (mode) {
        chat_puts("\n");
    }
    mode = 0;
    chat_puts(line);
    chat_puts("\n");
}

size_t her_chat_read(size_t from, char *buf, size_t size, size_t *next) {
    if (chat_lock == NULL) {        // not started yet
        *next = 0;
        return 0;
    }
    xSemaphoreTake(chat_lock, portMAX_DELAY);
    if (from < chat_start || from > chat_end) {
        from = chat_start;
    }
    size_t n = chat_end - from < size ? chat_end - from : size;
    // not inside a character: the reader decodes each part on its own
    while (n > 0 && from + n < chat_end && (chat[(from + n) % CHAT_BYTES] & 0xC0) == 0x80) {
        n--;
    }
    for (size_t i = 0; i < n; i++) {
        buf[i] = chat[(from + i) % CHAT_BYTES];
    }
    *next = from + n;
    xSemaphoreGive(chat_lock);
    return n;
}

// How the last restart's wait went, told at the next start (the log does not survive a restart)
#define STOP_SEEN 0x5704
static RTC_NOINIT_ATTR struct {
    uint16_t seen;
    uint16_t writing;   // changes still in progress at the end of the wait
    int32_t ms;
} last_stop;


// Her ask tool (ADR-010): the question goes on the screen; its answer comes back as an event
static bool ui_ask(const char *question, const char *const *answers, int n, const char *preferred, int seconds,
                   char *out, size_t size) {
    char err[128];
    const uint32_t id = questions_ask(question, answers, n, preferred, seconds, err, sizeof err);
    if (id == 0) {
        snprintf(out, size, "Not asked: %s.", err);
        return false;
    }
    snprintf(out, size, "Asked. It is on the screen until someone answers or its time runs out%s; the answer comes "
             "as something that happens to you.", n ? " (then your own choice stands)" : "");
    return true;
}


void her_storage_stop(void) {
    const int64_t start = esp_timer_get_time();
    const bool quiet = plat_writes_stop(STOP_WAIT_MS);
    last_stop.ms = (int32_t) ((esp_timer_get_time() - start) / 1000);
    last_stop.writing = !quiet;
    last_stop.seen = STOP_SEEN;
    ESP_LOGI(TAG, "Her storage %s after %d ms", quiet ? "is still" : "is still writing", (int) last_stop.ms);
}


static void tell_last_stop(void) {
    if (last_stop.seen == STOP_SEEN && esp_reset_reason() == ESP_RST_SW) {
        if (last_stop.writing) {
            ESP_LOGW(TAG, "The last restart waited %d ms for her storage, and went on with a write unfinished",
                     (int) last_stop.ms);
        } else {
            ESP_LOGI(TAG, "The last restart waited %d ms for her storage", (int) last_stop.ms);
        }
    }
    last_stop.seen = 0;
}


const char *her_storage(void) {
    return dev->storage;
}


static void path_of(char *out, size_t size, const char *rel) {
    snprintf(out, size, "%s/%s", dev->storage, rel);
}


bool her_busy(void) {
    return busy;
}


her_state_t her_state(void) {
    return !on || !opened ? HER_OFF : busy ? (mode == 2 ? HER_TALKING : HER_THINKING) : trouble ? HER_TROUBLE : HER_READY;
}


void her_set_on(bool answer) {
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_ON, answer);
        nvs_commit(h);
        nvs_close(h);
    }
    if (answer && !on) {
        uint32_t now;
        char none[1];
        events_read(UINT32_MAX, none, sizeof none, &now);
        events_from = now;            // what happened while she was off was another agent's to answer
    }
    on = answer;
    ESP_LOGI(TAG, "Her agent is %s", on ? "on" : "off");
    chat_line("[harness] Her agent is %s", on ? "on" : "off: another agent drives the unit");
}


bool her_on(void) {
    return on;
}

// ------------------------------------------------------------ what the harness shows
// Her face rests on her mood, which her feelings make and time fades
static void show_mood(void) {
    her_face_mood(mood_expression(plat_epoch()));
}


static bool face_this_turn;   // she showed an expression this turn: it stays through her words, then fades

// "Thinking" ends: the face she chose this turn, or her mood's
static void own_face(void) {
    show_mood();
    if (face_this_turn) {
        her_face_express(ag.face);
    } else {
        her_face_settle();
    }
}

static void say_words(const char *text, bool whole);


static void ui_text(const char *s, size_t n) {
    if (words_n == 0) {
        own_face();             // with her first word
    }
    rtt_token();
    rtt_word();
    rtt_ask(RTT_WORDS, NULL);
    if (mode != 2) {
        chat_puts(mode ? "\n" : "");
        chat_puts(ag.set.name);
        chat_puts(": ");
    }
    mode = 2;
    chat_put(s, n);
    if (words_n + n + 1 > words_cap) {
        size_t cap = (words_n + n + 1) * 2;
        char *w = heap_caps_realloc(words, cap, MALLOC_CAP_SPIRAM);
        if (w == NULL) {
            return;
        }
        words = w;
        words_cap = cap;
    }
    memcpy(words + words_n, s, n);
    words_n += n;
    words[words_n] = '\0';
    say_words(words, false);
}

// Her last n bytes of words were not kept (her engine declined part way): off the bubble, and the chat says so
static void ui_retract(size_t n) {
    words_n = n < words_n ? words_n - n : 0;
    if (words) {
        words[words_n] = '\0';
        say_words(words, false);
    }
    if (mode) {
        chat_puts("\n");
        mode = 0;
    }
    chat_line("[the words above were withdrawn: her engine did not keep them]");
}

static bool thinking_line;   // the next character of her thinking starts a line of the chat

// Every line of her thinking is marked, so the page never shows it as her words
static void ui_thinking(const char *s, size_t n) {
    rtt_token();
    if (mode != 1) {
        if (mode == 0 && words_n == 0) {     // not over words she has said this turn
            rtt_ask(RTT_THINK, NULL);
            her_face_express("thinking");
        }
        chat_puts(mode ? "\n" : "");
        thinking_line = true;
    }
    mode = 1;
    while (n) {
        if (thinking_line) {
            chat_puts("(thinking) ");
            thinking_line = false;
        }
        const char *nl = memchr(s, '\n', n);
        const size_t k = nl ? (size_t) (nl - s) + 1 : n;
        chat_put(s, k);
        thinking_line = nl != NULL;
        s += k;
        n -= k;
    }
}

static void ui_face(const char *expression, const char *look) {
    rtt_ask(RTT_FACE, expression);
    face_this_turn = true;
    her_face_express(expression);
    her_face_look(look, LOOK_HOLD_MS);
    chat_line("[face: %s, looking %s]", expression, look);
}

// What her face can show: her face pack's list
static const char *ui_faces(void) {
    return face_pack_text("faces");
}

// Her wardrobe (ADR-013), for her dress tool: her face pack's, read once when her agent opens
static const char *ui_wardrobe(void) {
    static char text[2048];
    her_face_wardrobe_text(text, sizeof text);
    return text;
}

// What she did, in the chat, a name of it as words ("living_room")
static void did(const char *what, const char *name) {
    char words[48];
    snprintf(words, sizeof words, "%s", name);
    for (char *c = words; *c; c++) {
        *c = *c == '_' ? ' ' : *c;
    }
    chat_line("[%s %s]", what, words);
}

static bool ui_dress(const char *kind, const char *item, char *out, size_t n) {
    char err[96];
    if (!dev->dress(kind, item, err, sizeof err)) {
        snprintf(out, n, "%s", err);
        return false;
    }
    did(strcmp(item, "none") == 0 ? "took off her" : "put on:", strcmp(item, "none") == 0 ? kind : item);
    snprintf(out, n, strcmp(item, "none") == 0 ? "your %s taken off" : "%s on", strcmp(item, "none") == 0 ? kind : item);
    return true;
}

static void ui_worn(char *out, size_t n) {
    her_face_worn_words(out, n);
}

// Where she is (ADR-015), on a device with places
static const char *ui_places(void) {
    return dev->places != NULL ? dev->places() : NULL;
}

static bool ui_go(const char *place, char *out, size_t n) {
    char err[96];
    if (!dev->go(place, err, sizeof err)) {
        snprintf(out, n, "%s", err);
        return false;
    }
    did("went to the", place);
    dev->where(out, n);
    return true;
}

static void ui_where(char *out, size_t n) {
    dev->where(out, n);
}

static bool ui_see(const char *asking, void (*picture)(void *ctx, const uint8_t *jpeg, size_t size), void *ctx, char *out,
                   size_t n) {
    const bool ok = dev->see(asking, picture, ctx, out, n);
    if (((const buf_t *) ctx)->n > 0) {
        chat_line("[looked through the camera]");
    } else {
        chat_line("[wanted to look through the camera: %.300s]", asking);
    }
    return ok;
}

static void ui_sensors(char *out, size_t n) {
    dev->sensors(out, n);
}

static void ui_tool(const char *name, const char *input) {
    if (strcmp(name, "dress") != 0 && strcmp(name, "go") != 0 && strcmp(name, "see") != 0) {        // those say what came of it
        chat_line("[%s %.200s%s]", name, input, strlen(input) > 200 ? "..." : "");
    }
    if (!strcmp(name, "feel")) {
        show_mood();   // a feeling she recorded moves her mood now
    }
}

static void ui_note(const char *line) {
    ESP_LOGI(TAG, "%s", line);
    chat_line("[harness] %s", line);
}

static void ui_stats(const char *json) {
    ESP_LOGI(TAG, "Request %s", json);
    char words[200];
    agent_stats_words(json, words, sizeof words);
    chat_line("[%s]", words);
}

// ------------------------------------------------------------ her task
// From her settings: the time zone ("tz", POSIX form), so wall-clock times she reads are local; and her data folder,
// one per character (named by her character file), so each keeps her own transcripts, memories and mood
// The unit's time zone (ADR-011), in NVS: set at start, before her storage is mounted or anything reads the clock
#define NVS_TZ "tz"

static void zone_apply(const char *posix) {
    setenv("TZ", posix, 1);
    tzset();
}

void her_zone_start(void) {
    nvs_handle_t h;
    char tz[64] = "";
    size_t n = sizeof tz;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_str(h, NVS_TZ, tz, &n) != ESP_OK) {
            tz[0] = '\0';
        }
        nvs_close(h);
    }
    if (tz[0]) {
        zone_apply(tz);
    }
}

void her_zone(char *out, size_t size) {
    const char *tz = getenv("TZ");
    snprintf(out, size, "%s", tz ? tz : "");
}

// Kept in NVS (unless it is there already) and used from now
static bool zone_keep(const char *posix) {
    char now[64];
    her_zone(now, sizeof now);
    if (!strcmp(now, posix)) {
        return true;
    }
    zone_apply(posix);
    nvs_handle_t h;
    esp_err_t e = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (e == ESP_OK) {
        e = nvs_set_str(h, NVS_TZ, posix);
        if (e == ESP_OK) {
            e = nvs_commit(h);
        }
        nvs_close(h);
    }
    if (e != ESP_OK) {
        ESP_LOGW(TAG, "Time zone not kept: %s", esp_err_to_name(e));
    }
    return e == ESP_OK;
}

bool her_set_zone(const char *posix, char *err, size_t err_size) {
    if (!zone_keep(posix)) {
        snprintf(err, err_size, "could not keep it");
        return false;
    }
    return her_set_setting("tz", posix, err, err_size);
}

static void read_settings(char *data, size_t size) {
    char shared[PATH_LEN];
    path_of(shared, sizeof shared, SHARED_DATA);
    snprintf(data, size, "%s", shared);
    FILE *f = fopen(settings_path, "rb");
    if (f == NULL) {
        return;
    }
    char text[2048];
    const size_t n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    jarena_t a = {0};
    const jv_t *s = json_parse(&a, text, n);
    const char *tz = jstr(jget(s, "tz"), NULL);
    if (tz != NULL) {
        zone_keep(tz);   // her settings file and NVS agree (harness-setup writes the file)
    }
    const char *character = jstr(jget(s, "character"), "");
    const char *base = strrchr(character, '/');
    base = base ? base + 1 : character;
    const char *dot = strrchr(base, '.');
    const int len = dot ? (int) (dot - base) : (int) strlen(base);
    if (len > 0 && len < 40) {
        snprintf(data, size, "%s/%.*s", dev->storage, len, base);
        // The shared folder of an older firmware is hers: the character set when the unit started this firmware
        struct stat st;
        if (stat(data, &st) != 0 && stat(shared, &st) == 0) {
            if (rename(shared, data) == 0) {
                ESP_LOGI(TAG, "Her data moved to %s", data);
            } else {
                ESP_LOGW(TAG, "Could not move her data to %s", data);
            }
        }
    }
    jarena_free(&a);
}

static bool read_text(const char *path, char *text, size_t size, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return false;
    }
    *n = fread(text, 1, size - 1, f);
    text[*n] = '\0';
    fclose(f);
    return true;
}


// What the pages show of her (her settings, her characters by name), kept in memory: the screen's task reads them,
// and it must not touch flash (its stack is in PSRAM, which a flash access switches off). Read from her storage by the
// tasks that change it: at start, when she is opened or reloaded (an upload from the computer ends in a reload), and
// when a setting is written
#define KNOWN_TEXT 2048
#define KNOWN_CHARACTERS 8
static SemaphoreHandle_t known_lock;
typedef struct {
    char file[64], name[48];
} known_char_t;
static HEAPS_CAPS_ATTR char known_text[KNOWN_TEXT];          // her settings file
static size_t known_n;
static HEAPS_CAPS_ATTR known_char_t known_chars[KNOWN_CHARACTERS];
static int known_count;

static void character_name(const char *file, char *name, size_t size);
static void each_character(bool (*visit)(const char *file, const char *name, void *ctx), void *ctx);

typedef struct {
    known_char_t list[KNOWN_CHARACTERS];
    int count;
} found_t;

static bool know_character(const char *file, const char *name, void *ctx) {
    found_t *f = ctx;
    if (f->count < KNOWN_CHARACTERS) {
        snprintf(f->list[f->count].file, sizeof f->list[f->count].file, "%s", file);
        snprintf(f->list[f->count].name, sizeof f->list[f->count].name, "%s", name);
        f->count++;
    }
    return false;
}

static void know_text(const char *text, size_t n) {
    xSemaphoreTake(known_lock, portMAX_DELAY);
    known_n = n < KNOWN_TEXT ? n : KNOWN_TEXT - 1;
    memcpy(known_text, text, known_n);
    known_text[known_n] = '\0';
    xSemaphoreGive(known_lock);
}

static void know(void) {
    char *text = malloc(KNOWN_TEXT);
    size_t n = 0;
    if (text != NULL && read_text(settings_path, text, KNOWN_TEXT, &n)) {
        know_text(text, n);
    }
    free(text);
    found_t *f = calloc(1, sizeof *f);   // read from flash first, then swapped in: the lock is never held over flash
    if (f == NULL) {
        return;
    }
    each_character(know_character, f);
    xSemaphoreTake(known_lock, portMAX_DELAY);
    memcpy(known_chars, f->list, sizeof known_chars);
    known_count = f->count;
    xSemaphoreGive(known_lock);
    free(f);
}

void her_setting(const char *key, char *out, size_t size) {
    out[0] = '\0';
    if (known_lock == NULL) {
        return;
    }
    xSemaphoreTake(known_lock, portMAX_DELAY);
    jarena_t a = {0};
    const jv_t *v = jget(json_parse(&a, known_text, known_n), key);
    if (v != NULL && v->t == J_STR) {
        snprintf(out, size, "%s", v->s);
    } else if (v != NULL && v->t == J_NUM) {
        snprintf(out, size, "%.15g", v->num);
    } else if (v != NULL && v->t == J_BOOL) {
        snprintf(out, size, "%s", v->b ? "true" : "false");
    }
    jarena_free(&a);
    xSemaphoreGive(known_lock);
}


// A member's value as JSON again (her settings are one flat object)
static void put_value(buf_t *b, const jv_t *v) {
    switch (v->t) {
        case J_STR: buf_json_str(b, v->s, v->n); break;
        case J_NUM: buf_printf(b, "%.15g", v->num); break;
        case J_BOOL: buf_puts(b, v->b ? "true" : "false"); break;
        default: buf_puts(b, "null"); break;
    }
}


// Writes some of her settings (each value already JSON: "\"text\"", "8080", "true"), keeping the rest, and reloads her
typedef struct {
    const char *key;
    const char *json;
} setting_kv_t;

static bool write_settings(const setting_kv_t *kv, int kv_n, char *err, size_t err_size) {
    enum { TEXT_BYTES = 2048 };
    char *text = malloc(TEXT_BYTES);   // off the stack: it is called from the settings' task (settings.c)
    if (text == NULL) {
        snprintf(err, err_size, "no memory");
        return false;
    }
    size_t n = 0;
    if (!read_text(settings_path, text, TEXT_BYTES, &n)) {
        n = 0;
        text[0] = '\0';
    }
    jarena_t a = {0};
    const jv_t *s = n ? json_parse(&a, text, n) : NULL;
    if (n && (s == NULL || s->t != J_OBJ)) {
        jarena_free(&a);
        free(text);
        snprintf(err, err_size, "her settings file is not a JSON object");
        return false;
    }
    buf_t b = {0};
    buf_puts(&b, "{\n");
    bool first = true;
    for (const jv_t *m = s ? s->kid : NULL; m != NULL; m = m->next) {
        bool replaced = false;
        for (int i = 0; i < kv_n; i++) {
            replaced = replaced || !strcmp(m->key, kv[i].key);
        }
        if (!replaced) {
            buf_printf(&b, "%s  ", first ? "" : ",\n");
            buf_json_str(&b, m->key, strlen(m->key));
            buf_puts(&b, ": ");
            put_value(&b, m);
            first = false;
        }
    }
    for (int i = 0; i < kv_n; i++) {
        buf_printf(&b, "%s  ", first ? "" : ",\n");
        buf_json_str(&b, kv[i].key, strlen(kv[i].key));
        buf_printf(&b, ": %s", kv[i].json);
        first = false;
    }
    buf_puts(&b, "\n}\n");
    jarena_free(&a);
    free(text);
    // Written whole beside it, then put in its place: a restart or power cut part way leaves the old file or the new
    // one, never an empty one (opening it to write empties it, and a crash there once lost her engine's settings)
    char coming[PATH_LEN + sizeof PLAT_NEW];
    snprintf(coming, sizeof coming, "%s" PLAT_NEW, settings_path);
    bool ok = !b.oom;
    plat_writing(true);
    FILE *f = ok ? fopen(coming, "wb") : NULL;
    ok = f != NULL && fwrite(b.p, 1, b.n, f) == b.n;
    if (f != NULL) {
        ok = fclose(f) == 0 && ok;
    }
    if (ok) {
        ok = plat_rename(coming, settings_path);    // replaced in one step, once nobody is reading it
    }
    plat_writing(false);
    if (ok) {
        know_text(b.p, b.n);
    }
    buf_free(&b);
    if (!ok) {
        snprintf(err, err_size, "could not write her settings (%s)", strerror(errno));
        return false;
    }
    her_send("/reload");
    return true;
}


bool her_set_setting(const char *key, const char *value, char *err, size_t err_size) {
    const bool number = !strcmp(key, "port") || !strcmp(key, "quiet_s");
    char *end = NULL;
    const double num = number ? strtod(value, &end) : 0;
    if (number && (end == value || *end != '\0' || num < 0 || num > 65535 || (num < 1 && !strcmp(key, "port")))) {
        snprintf(err, err_size, "a number from %d to 65535", !strcmp(key, "port") ? 1 : 0);
        return false;
    }
    buf_t v = {0};
    if (number) {
        buf_printf(&v, "%.15g", num);
    } else {
        buf_json_str(&v, value, strlen(value));
    }
    const setting_kv_t kv = {key, v.p ? v.p : "\"\""};
    const bool ok = !v.oom && write_settings(&kv, 1, err, err_size);
    buf_free(&v);
    return ok;
}


// Her window, and her budget with it (her conversation's ceiling: the same, as it was set up)
bool her_set_window(const char *value, char *err, size_t err_size) {
    char *end = NULL;
    const long w = strtol(value, &end, 10);
    if (end == value || *end != '\0' || w < 16384 || w > 2000000) {
        snprintf(err, err_size, "a number of tokens from 16384 to 2000000, as her engine's model takes");
        return false;
    }
    char n[16];
    snprintf(n, sizeof n, "%ld", w);
    const setting_kv_t kv[] = {{"window", n}, {"budget", n}};
    return write_settings(kv, 2, err, err_size);
}


void her_engine_url(char *out, size_t size) {
    char host[96], port[8], path[64], tls[8];
    her_setting("host", host, sizeof host);
    her_setting("port", port, sizeof port);
    her_setting("path", path, sizeof path);
    her_setting("tls", tls, sizeof tls);
    const bool https = !strcmp(tls, "true");
    const int p = atoi(port);
    if (!host[0]) {
        out[0] = '\0';
        return;
    }
    char at_port[12] = "";
    if (p && p != (https ? 443 : 80)) {
        snprintf(at_port, sizeof at_port, ":%d", p);
    }
    snprintf(out, size, "%s://%s%s%s", https ? "https" : "http", host, at_port, path[0] ? path : "/v1/messages");
}


bool her_set_engine_url(const char *url, char *err, size_t err_size) {
    const bool https = !strncmp(url, "https://", 8);
    if (!https && strncmp(url, "http://", 7) != 0) {
        snprintf(err, err_size, "a URL starting http:// or https://, such as https://api.anthropic.com/v1/messages");
        return false;
    }
    const char *host = url + (https ? 8 : 7);
    const size_t host_len = strcspn(host, ":/");
    const char *after = host + host_len;
    int port = https ? 443 : 80;
    if (*after == ':') {
        char *end = NULL;
        const long p = strtol(after + 1, &end, 10);
        if (end == after + 1 || p < 1 || p > 65535 || (*end && *end != '/')) {
            snprintf(err, err_size, "its port is a number from 1 to 65535");
            return false;
        }
        port = (int) p;
        after = end;
    }
    const char *path = *after == '/' ? after : "/v1/messages";
    if (host_len == 0 || host_len >= 96 || strlen(path) >= 64) {
        snprintf(err, err_size, "a host of up to 95 letters and a path of up to 63");
        return false;
    }
    for (size_t i = 0; i < host_len; i++) {
        const char c = host[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) {
            snprintf(err, err_size, "its host is a name or an address (letters, digits, '-' and '.')");
            return false;
        }
    }
    char host_json[110], port_json[8];
    buf_t h = {0}, pa = {0};
    char host_text[96];
    snprintf(host_text, sizeof host_text, "%.*s", (int) host_len, host);
    buf_json_str(&h, host_text, strlen(host_text));
    buf_json_str(&pa, path, strlen(path));
    snprintf(host_json, sizeof host_json, "%s", h.p ? h.p : "\"\"");
    snprintf(port_json, sizeof port_json, "%d", port);
    const setting_kv_t kv[] = {
        {"host", host_json}, {"port", port_json}, {"path", pa.p ? pa.p : "\"/v1/messages\""}, {"tls", https ? "true" : "false"},
    };
    const bool ok = !h.oom && !pa.oom && write_settings(kv, 4, err, err_size);
    buf_free(&h);
    buf_free(&pa);
    return ok;
}


// Her engines' keys, in NVS apart from her storage, one per host (ADR-011): read by her harness (plat_secret) for the
// host each request goes to, never shown. The Engine key setting is the key of the engine at her URL
static void key_name(char *out, size_t size) {
    char host[96];
    her_setting("host", host, sizeof host);
    snprintf(out, size, "key:%s", host);
}

void her_engine_key_state(char *out, size_t size) {
    char name[110], key[160];
    key_name(name, sizeof name);
    snprintf(out, size, "%s", plat_secret(name, key, sizeof key) ? "set" : "not set");
    memset(key, 0, sizeof key);
}

bool her_set_engine_key(const char *key, char *err, size_t err_size) {
    if (strlen(key) >= 160) {
        snprintf(err, err_size, "a key of up to 159 characters");
        return false;
    }
    char name[110];
    key_name(name, sizeof name);
    if (!plat_secret_set(name, key)) {
        snprintf(err, err_size, "could not keep it");
        return false;
    }
    ESP_LOGI(TAG, "Her engine's key %s", key[0] ? "set" : "cleared");
    her_send("/reload");
    return true;
}

// A key kept before keys were kept per host (one "api_key") goes to the host her settings name, once
static void keys_by_host(void) {
    nvs_handle_t nv;
    char key[160];
    size_t len = sizeof key;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nv) != ESP_OK) {
        return;
    }
    if (nvs_get_str(nv, "api_key", key, &len) == ESP_OK) {
        char name[110];
        key_name(name, sizeof name);
        if (key[0] && plat_secret_set(name, key)) {
            ESP_LOGI(TAG, "Her engine's key is now kept for %s", name + 4);
        }
        nvs_erase_key(nv, "api_key");
        nvs_commit(nv);
    }
    memset(key, 0, sizeof key);
    nvs_close(nv);
}


// A character's name, from the first line of her file ("You are Claude-chan: ..."), or the file's own name
static void character_name(const char *file, char *name, size_t size) {
    char path[PATH_LEN], line[120] = "";
    path_of(path, sizeof path, file);
    FILE *f = fopen(path, "rb");
    const size_t n = f ? fread(line, 1, sizeof line - 1, f) : 0;
    if (f != NULL) {
        fclose(f);
    }
    line[n] = '\0';
    const char *from = !strncmp(line, "You are ", 8) ? line + 8 : NULL;
    const size_t len = from ? strcspn(from, ":,.\n") : 0;
    if (len > 0 && len < size) {
        snprintf(name, size, "%.*s", (int) len, from);
    } else {
        const char *dot = strrchr(file, '.');
        snprintf(name, size, "%.*s", dot ? (int) (dot - file) : (int) strlen(file), file);
    }
}


// Each character file on her storage, by name: `visit` stops the walk by returning true
static void each_character(bool (*visit)(const char *file, const char *name, void *ctx), void *ctx) {
    DIR *d = opendir(dev->storage);
    for (struct dirent *e = d ? readdir(d) : NULL; e != NULL; e = readdir(d)) {
        const size_t len = strlen(e->d_name);
        if (len > 3 && !strcasecmp(e->d_name + len - 3, ".md")) {
            char name[48];
            character_name(e->d_name, name, sizeof name);
            if (visit(e->d_name, name, ctx)) {
                break;
            }
        }
    }
    if (d != NULL) {
        closedir(d);
    }
}


typedef struct {
    char *out;
    size_t size, at;
    int count;
} names_t;

static bool add_name(const char *file, const char *name, void *ctx) {
    (void) file;
    names_t *l = ctx;
    const size_t len = strlen(name);
    if (l->at + len + 2 <= l->size) {
        memcpy(l->out + l->at, name, len + 1);
        l->at += len + 1;
        l->count++;
    }
    return false;
}

int her_characters(char *out, size_t size) {
    names_t l = {out, size, 0, 0};
    if (known_lock != NULL) {
        xSemaphoreTake(known_lock, portMAX_DELAY);
        for (int i = 0; i < known_count; i++) {
            add_name(known_chars[i].file, known_chars[i].name, &l);
        }
        xSemaphoreGive(known_lock);
    }
    if (size) {
        out[l.at < size ? l.at : size - 1] = '\0';
    }
    return l.count;
}


void her_character(char *out, size_t size) {
    char file[64];
    her_setting("character", file, sizeof file);
    out[0] = '\0';
    if (!file[0] || known_lock == NULL) {
        return;
    }
    xSemaphoreTake(known_lock, portMAX_DELAY);
    for (int i = 0; i < known_count && !out[0]; i++) {
        if (!strcmp(known_chars[i].file, file)) {
            snprintf(out, size, "%s", known_chars[i].name);
        }
    }
    xSemaphoreGive(known_lock);
    if (!out[0]) {
        snprintf(out, size, "%s", file);   // a file not on her storage (yet): its own name
    }
}


typedef struct {
    const char *name;
    char file[64];
} find_t;

static bool match_name(const char *file, const char *name, void *ctx) {
    find_t *f = ctx;
    if (!strcmp(name, f->name)) {
        snprintf(f->file, sizeof f->file, "%s", file);
        return true;
    }
    return false;
}

bool her_set_character(const char *name, char *err, size_t err_size) {
    find_t f = {name, ""};
    each_character(match_name, &f);
    if (!f.file[0]) {
        snprintf(err, err_size, "no character %s on her storage", name);
        return false;
    }
    // Her name in the chat follows her character
    return her_set_setting("name", name, err, err_size) && her_set_setting("character", f.file, err, err_size);
}


static void open_her(void) {
    if (ready) {
        agent_close(&ag);
        ready = false;
    }
    know();   // her settings and characters as her storage has them now
    keys_by_host();
    char data[PATH_LEN];
    read_settings(data, sizeof data);
    const hx_ui_t ui = {ui_text,    ui_thinking, ui_face,  ui_tool, ui_note, ui_stats, ui_sensors, ui_faces, ui_ask,
                        ui_retract, ui_wardrobe, ui_dress, ui_worn, ui_places, ui_go, ui_where, dev->see ? ui_see : NULL};
    char err[300];
    ready = agent_open(&ag, settings_path, data, ui, err, sizeof(err));
    trouble = !ready;
    opened = true;
    if (!ready) {
        ESP_LOGW(TAG, "Not started: %s", err);
        chat_line("[harness] Not started: %s. Upload her settings from the computer: "
                  "venv\\Scripts\\python.exe tools/remote/xh.py harness-setup", err);
        return;
    }
    show_mood();
}

// Her words go to the screen as well as the chat page
static bool turn_from_chat;

static void say_words(const char *text, bool whole) {
    if (dev->say != NULL) {
        dev->say(text, whole, turn_from_chat);
    }
}


static void working(bool on) {
    if (dev->working != NULL) {
        dev->working(on);
    }
}


static void round_trip(const char *cause, const char *what, int64_t at_us) {
    rtt_begin(cause, what, at_us, dev->dark != NULL && dev->dark());
}

static void turn(const char *text) {
    words_n = 0;
    if (words) {
        words[0] = '\0';
    }
    mode = 0;
    face_this_turn = false;
    const bool answered = agent_turn(&ag, text);
    trouble = !answered;
    if (mode) {
        chat_puts("\n");
        mode = 0;
    }
    // Her engine gave nothing usable, nor answered in her words: a line in her place, the device's (ADR-011)
    if (!answered && words_n == 0 && ag.placeholder[0]) {
        chat_line("[in her place] %s", ag.placeholder);
        her_face_settle();
        rtt_ask(RTT_WORDS, NULL);
        say_words(ag.placeholder, true);
        rtt_end(false);
        return;
    }
    if (ag.silent) {
        chat_line("[she let it pass]");
        words_n = 0;   // nothing she wrote on the way is said
    }
    if (words_n == 0) {
        own_face();
    }
    say_words(words_n ? words : "", true);
    rtt_end(answered);
    agent_after_turn(&ag);   // her conversation summed up if it has grown long: after her words, not before them
}

// The characters in this repository (harness/characters), in the firmware: each written to her storage when it is not
// there, so a unit fresh from the flasher can be given her engine in a browser alone (ADR-009). One there already, an
// upload from harness-setup, is kept
extern const char claude_chan_start[] asm("_binary_claude_chan_md_start");
extern const char claude_chan_end[] asm("_binary_claude_chan_md_end");
extern const char deepseek_chan_start[] asm("_binary_deepseek_chan_md_start");
extern const char deepseek_chan_end[] asm("_binary_deepseek_chan_md_end");
extern const char xiaoman_start[] asm("_binary_xiaoman_md_start");
extern const char xiaoman_end[] asm("_binary_xiaoman_md_end");

static void write_builtin_characters(void) {
    const struct {
        const char *file, *start, *end;
    } builtin[] = {
        {"claude_chan.md", claude_chan_start, claude_chan_end},
        {"deepseek_chan.md", deepseek_chan_start, deepseek_chan_end},
        {"xiaoman.md", xiaoman_start, xiaoman_end},
    };
    for (size_t i = 0; i < sizeof builtin / sizeof builtin[0]; i++) {
        struct stat st;
        char path[PATH_LEN];
        path_of(path, sizeof path, builtin[i].file);
        if (stat(path, &st) == 0) {
            continue;
        }
        FILE *f = fopen(path, "wb");
        const size_t n = builtin[i].end - builtin[i].start - 1;   // without the NUL EMBED_TXTFILES adds
        const bool ok = f != NULL && fwrite(builtin[i].start, 1, n, f) == n;
        if (f != NULL) {
            fclose(f);
        }
        ESP_LOGI(TAG, "%s %s", ok ? "Wrote" : "Could not write", path);
    }
}


// ---- The chat from before the restart: the end of her conversation, from its transcript, as it was told then

#define EARLIER_READ (96 * 1024)        // of the transcript
#define EARLIER_CHAT (32 * 1024)        // of the chat made from it

static void earlier_thinking(buf_t *out, const char *s, size_t n) {
    while (n > 0) {
        const char *nl = memchr(s, '\n', n);
        const size_t k = nl != NULL ? (size_t) (nl - s) : n;
        if (k > 0) {
            buf_puts(out, "(thinking) ");
            buf_put(out, s, k);
            buf_puts(out, "\n");
        }
        s += nl != NULL ? k + 1 : k;
        n -= nl != NULL ? k + 1 : k;
    }
}

static void earlier_tool(buf_t *out, const char *name, const jv_t *input) {
    if (strcmp(name, "face") == 0) {
        buf_printf(out, "[face: %s, looking %s]\n", jstr(jget(input, "expression"), "as before"), jstr(jget(input, "look"), "centre"));
        return;
    }
    buf_printf(out, "[%s {", name);
    for (const jv_t *k = input != NULL && input->t == J_OBJ ? input->kid : NULL; k != NULL; k = k->next) {
        buf_printf(out, "\"%s\":", k->key);
        put_value(out, k);
        buf_puts(out, k->next != NULL ? "," : "");
    }
    buf_puts(out, "}]\n");
}

static void earlier_message(buf_t *out, const char *line, size_t n) {
    jarena_t a = {0};
    jv_t *m = json_parse(&a, line, n);
    const bool user = strcmp(jstr(jget(m, "role"), ""), "user") == 0;
    const jv_t *c = jget(m, "content");
    for (const jv_t *b = c != NULL && c->t == J_ARR ? c->kid : NULL; b != NULL; b = b->next) {
        const char *type = jstr(jget(b, "type"), "");
        const jv_t *t = jget(b, strcmp(type, "thinking") == 0 ? "thinking" : "text");
        if (strcmp(type, "tool_use") == 0) {
            earlier_tool(out, jstr(jget(b, "name"), ""), jget(b, "input"));
        } else if (t == NULL || t->t != J_STR || t->n == 0) {
            continue;
        } else if (strcmp(type, "thinking") == 0) {
            earlier_thinking(out, t->s, t->n);
        } else if (user) {
            const bool device = strncmp(t->s, "[device]", 8) == 0;
            if (!device || strstr(t->s, "Something happened to you") != NULL) {
                buf_printf(out, "\n%s%s\n", device ? "" : "you> ", t->s);
            }
        } else {
            buf_printf(out, "%s: %s\n", ag.set.name, t->s);
        }
    }
    jarena_free(&a);
}

static void tell_earlier(void) {
    char rel[40], path[PATH_LEN];
    conv_rel(ag.conv, rel, sizeof rel);
    store_path(path, sizeof path, rel);
    FILE *f = fopen(path, "rb");
    char *got = heap_caps_malloc(EARLIER_READ, MALLOC_CAP_SPIRAM);
    if (f != NULL && got != NULL) {
        fseek(f, 0, SEEK_END);
        const long size = ftell(f), from = size > EARLIER_READ ? size - EARLIER_READ : 0;
        fseek(f, from, SEEK_SET);
        const char *end = got + fread(got, 1, EARLIER_READ, f), *at = got;
        if (from > 0) {                                 // it starts inside a message
            at = memchr(got, '\n', (size_t) (end - got));
            at = at != NULL ? at + 1 : end;
        }
        buf_t out = {0};
        while (at < end) {
            const char *nl = memchr(at, '\n', (size_t) (end - at));
            nl = nl != NULL ? nl : end;
            at += *at == ',';
            if (nl > at) {
                earlier_message(&out, at, (size_t) (nl - at));
            }
            at = nl + 1;
        }
        const char *s = out.p;
        if (out.n > EARLIER_CHAT) {                     // from the start of something you said, or that happened
            s = strstr(out.p + out.n - EARLIER_CHAT, "\n\n");
        }
        if (s != NULL && !out.oom) {
            chat_puts(s);                               // at once: whoever reads it finds all of it or none
        }
        buf_free(&out);
    }
    heap_caps_free(got);
    if (f != NULL) {
        fclose(f);
    }
}


static void her_task(void *arg) {
    (void) arg;
    plat_finish_changes(dev->storage);
    write_builtin_characters();
    open_her();
    if (ready && dev->earlier) {
        tell_earlier();
    }
    // A quiet compaction due at start needs the engine: give Wi-Fi a moment to connect first
    for (int i = 0; i < 300 && !wifi_connected(); i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    working(false);     // opened: again for each turn of hers (ADR-012)
    for (;;) {
        // Woken by a message, a quiet compaction coming due, or each minute: her mood fades with time
        const int left = ready ? agent_quiet_left_s(&ag) : -1;
        const int wait_s = left < 0 || left > MOOD_EVERY_S ? MOOD_EVERY_S : left;
        char *msg = NULL;
        if (xQueueReceive(inbox, &msg, pdMS_TO_TICKS(wait_s * 1000 + 50)) != pdTRUE) {
            if (ready && on) {
                show_mood();
            }
            if (on && left >= 0 && left <= wait_s) {
                busy = true;
                working(true);
                agent_idle(&ag);
                busy = false;
                working(false);
            }
            continue;
        }
        if (msg == &event_mark) {
            static char happened[1024];
            if (!on) {
                event_queued = false;
                continue;               // another agent answers them: they wait in the feed
            }
            // One that came while she was answering has waited already: its turn starts at once
            const int64_t latest_us = events_told_at_us(events_from) + EVENT_GATHER_MS * 1000LL;
            for (;;) {
                const int64_t quiet_us = events_newest_us() + EVENT_QUIET_MS * 1000LL;
                const int64_t left_us = (quiet_us < latest_us ? quiet_us : latest_us) - esp_timer_get_time();
                if (left_us <= 0) {
                    break;
                }
                vTaskDelay(pdMS_TO_TICKS(left_us / 1000 + 1));
            }
            event_queued = false;
            const uint32_t first = events_from;
            if (events_sentence(events_from, happened, sizeof happened, &events_from) && ready) {
                busy = true;
                working(true);
                chat_line("\n%s", happened);
                round_trip("event", happened, events_told_at_us(first));
                turn_from_chat = false;
                turn(happened);
                busy = false;
                working(false);
            }
            if (events_told_at_us(events_from) != 0) {
                event_arrived();        // more than one message holds: the rest are her next turn
            }
            continue;
        }
        busy = true;
        working(true);
        const int64_t msg_at = sent_take();
        chat_line("");
        chat_puts("you> ");          // whole, however long
        chat_puts(msg);
        chat_puts("\n");
        if (!on && strcmp(msg, "/reload") != 0) {
            chat_line("[harness] Her agent is off: another agent drives the unit (POST /her?on=1 turns her on)");
        } else if (!strcmp(msg, "/reload")) {
            open_her();
            if (ready) {
                chat_line("[harness] Reloaded her settings and character");
            }
        } else if (!ready) {
            open_her();   // settings may have arrived since
            if (ready && msg[0] != '/') {
                messages++;
                round_trip("chat", msg, msg_at);
                turn_from_chat = true;
                turn(msg);
            }
        } else if (!strcmp(msg, "/compact")) {
            agent_compact(&ag, "asked");
        } else if (!strcmp(msg, "/status")) {
            chat_line("[harness] conversation %d, %ld tokens, quiet compaction in %d s; memory %u KB now, %u KB peak, "
                      "cap %u KB; storage %u of %u KB%s%s", ag.conv, ag.tokens, agent_quiet_left_s(&ag),
                      (unsigned) (hx_mem.now / 1024), (unsigned) (hx_mem.peak / 1024), (unsigned) (hx_mem.cap / 1024),
                      (unsigned) (hx_store.used / 1024), (unsigned) (hx_store.cap / 1024),
                      ag.summed[0] ? "; last summed up: " : "", ag.summed);
        } else if (msg[0] == '/') {
            chat_line("[harness] commands: /compact, /status, /reload");
        } else {
            messages++;
            round_trip("chat", msg, msg_at);
            turn_from_chat = true;
            turn(msg);
        }
        free(msg);
        busy = false;
        working(false);
    }
}

static void clock_set(struct timeval *tv) {
    char when[64];
    plat_local_time(tv->tv_sec, when, sizeof(when));
    ESP_LOGI(TAG, "Clock set: %s", when);
}



uint32_t her_messages(void) {
    return messages;
}


bool her_send(const char *text) {
    if (inbox == NULL) {
        return false;
    }
    char *copy = strdup(text);
    if (copy == NULL) {
        return false;
    }
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&sent_lock);
    if (xQueueSend(inbox, &copy, 0) != pdTRUE) {
        taskEXIT_CRITICAL(&sent_lock);
        free(copy);
        return false;
    }
    sent_at[sent_in++ % (INBOX + 1)] = now;
    taskEXIT_CRITICAL(&sent_lock);
    return true;
}



void her_start(const her_device_t *device) {
    dev = device;
    path_of(settings_path, sizeof settings_path, "settings.json");
    known_lock = xSemaphoreCreateMutex();
    chat = heap_caps_malloc(CHAT_BYTES, MALLOC_CAP_SPIRAM);
    chat_lock = xSemaphoreCreateMutex();
    inbox = xQueueCreate(INBOX, sizeof(char *));
    if (chat == NULL || chat_lock == NULL || inbox == NULL) {
        ESP_LOGE(TAG, "No memory to start");
        inbox = NULL;
        return;
    }
    events_on_add(event_arrived);
    nvs_handle_t h;
    uint8_t v = 1;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, NVS_ON, &v);
        nvs_close(h);
    }
    on = v != 0;
    ESP_LOGI(TAG, "Her agent is %s", on ? "on" : "off");

    // The wall clock, for the times she is told. NTP starts again each time the unit gets its address: started
    // before that, its first try fails and it may not try again for long. The network's own time server (DHCP) is
    // asked first, in the first place; pool.ntp.org stays in the second, put back after each new address (ADR-011)
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    sntp.server_from_dhcp = true;
    sntp.index_of_first_server = 1;
    sntp.renew_servers_after_new_IP = true;
    sntp.ip_event_to_renew = IP_EVENT_STA_GOT_IP;
    sntp.sync_cb = clock_set;
    if (esp_netif_sntp_init(&sntp) != ESP_OK) {
        ESP_LOGW(TAG, "NTP didn't start: she won't know the time");
    }

    const esp_err_t ret = dev->mount();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Her storage: %s", esp_err_to_name(ret));
        chat_line("[harness] Her storage can't be mounted: %s", esp_err_to_name(ret));
        inbox = NULL;
        return;
    }
    tell_last_stop();
    if (esp_register_shutdown_handler(her_storage_stop) != ESP_OK) {    // every restart waits for her storage
        ESP_LOGE(TAG, "A restart won't wait for her storage: no room for its shutdown handler");
    }
    plat_volume_is(dev->room);
    // Her stack is in internal RAM (tasks that write to flash can't have theirs in PSRAM), kept for her when the
    // firmware is built: taken from the heap at start, it needs one free block this large, which other start-up
    // allocations can leave none of (ADR-010: once they did, and she did not start)
    static StackType_t stack[TASK_STACK / sizeof(StackType_t)];
    static StaticTask_t tcb;
    xTaskCreateStaticPinnedToCore(her_task, "her", TASK_STACK, NULL, PRIO_HER, stack, &tcb, CORE_HER);
}
