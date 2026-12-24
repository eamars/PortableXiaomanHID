#include "standby.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "display_stats.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "events.h"
#include "freertos/FreeRTOS.h"
#include "her_face.h"
#include "lvgl.h"
#include "nvs.h"
#include "questions.h"
#include "screen.h"
#include "settings.h"
#include "web.h"

#define TAG "Standby"
#define KEPT 32
#define TICK_MS 200
#define DIM_S 10                 // the last seconds before dark, dimmed
#define OFF_DEFAULT_S 300
#define NVS_NAMESPACE "screen"
#define NVS_OFF "off_s"

typedef struct {
    int64_t at;          // the cause (µs)
    int64_t lit;         // lighting from dark: the panel on again
    int64_t frame;       // lighting from dark: the first frame drawn after it
    standby_state_t from, to;
    char cause[48];
} change_t;

static const standby_device_t *device;
static const char *const NAMES[] = {"awake", "dimming", "dark"};

EXT_RAM_BSS_ATTR static change_t ring[KEPT];
static uint32_t changes;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
// Kept under the lock: read by any task
static standby_state_t state = STANDBY_AWAKE;
static int64_t since_us, activity_us;
static char activity_cause[48] = "start";
static int32_t off_s = -1;       // read from NVS when first needed
// The screen's task's own
static bool face_down;
static lv_timer_t *fading;       // going dark: the panel's light going out, still on (ADR-014)
static int64_t dark_since_us;


static int32_t off_seconds(void) {
    if (off_s < 0) {
        int32_t v = OFF_DEFAULT_S;
        nvs_handle_t h;
        if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
            nvs_get_i32(h, NVS_OFF, &v);
            nvs_close(h);
        }
        off_s = v >= 0 ? v : OFF_DEFAULT_S;
    }
    return off_s;
}


// The fade to dark done: her clock stopped, the panel off and asleep. On the screen's task
static void fade_done(lv_timer_t *t) {
    (void) t;
    fading = NULL;                       // a timer run once deletes itself
    her_face_set_dark(true);
    device->dark(true);
}


// On the screen's task: to the new state, for the cause given. Dark begins with the panel's fade to brightness 0,
// her face still moving; lit during the fade, the brightness only goes back
static void go(standby_state_t to, const char *cause, int64_t at) {
    const standby_state_t from = state;
    if (to == from) {
        return;
    }
    change_t c = {.at = at, .from = from, .to = to};
    snprintf(c.cause, sizeof c.cause, "%s", cause);
    if (to == STANDBY_DARK) {
        device->light(0);
        fading = lv_timer_create(fade_done, device->fade_ms, NULL);
        lv_timer_set_repeat_count(fading, 1);
    } else if (from == STANDBY_DARK && fading != NULL) {
        lv_timer_delete(fading);
        fading = NULL;
        device->light(device->brightness());
        c.lit = esp_timer_get_time();
    } else if (from == STANDBY_DARK) {
        device->dark(false);
        c.lit = esp_timer_get_time();
        her_face_set_dark(false);
    }
    if (to == STANDBY_DIMMING) {
        device->light(LV_MIN(device->dimmed, device->brightness()));
    } else if (to == STANDBY_AWAKE && from == STANDBY_DIMMING) {
        device->light(device->brightness());
    }
    taskENTER_CRITICAL(&lock);
    ring[changes % KEPT] = c;
    changes++;
    state = to;
    since_us = esp_timer_get_time();
    taskEXIT_CRITICAL(&lock);
    ESP_LOGI(TAG, "{\"screen\":\"%s\",\"why\":\"%s\"}", NAMES[to], cause);
}


// On the screen's task: lit again for a cause, unless she lies face down (only lifting her lights a screen facing
// the table). From dark, the cause is said in her feed, quietly: the touch or the pick-up that lit it is an event of
// its own, which starts her turn
static void light(const char *cause, int64_t at) {
    if (face_down || state == STANDBY_AWAKE) {
        return;
    }
    const bool was_dark = state == STANDBY_DARK;
    go(STANDBY_AWAKE, cause, at);
    if (was_dark) {
        events_add_quiet("your screen lit: %s", cause);
    }
}

static void do_light(void *arg) {
    char *cause = *(char **) arg;
    light(cause, esp_timer_get_time());
    free(cause);
}


void standby_activity(const char *cause) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    activity_us = now;
    snprintf(activity_cause, sizeof activity_cause, "%s", cause);
    const bool lit = state == STANDBY_AWAKE;
    taskEXIT_CRITICAL(&lock);
    if (!lit) {
        char *copy = strdup(cause);
        if (copy != NULL && !screen_run(do_light, &copy, sizeof copy)) {
            free(copy);
        }
    }
}

bool standby_waking_touch(bool pressed, bool *waking) {
    if (!pressed) {
        *waking = false;           // lifted: the next touch is an ordinary one
        return false;
    }
    if (!*waking) {
        *waking = state == STANDBY_DARK;
        standby_activity("someone touched it");
    }
    return *waking;
}

bool standby_waking_key(bool held) {
    static bool waking;
    if (!held) {
        waking = state == STANDBY_DARK;
    }
    standby_activity("someone typed");
    return waking;
}

void standby_show(const char *cause) {
    standby_activity(cause);
}


// What holds the screen on (never dark while any holds), its words; NULL if nothing. On the screen's task
static const char *held(void) {
    question_t q;
    if (questions_first(&q)) {
        return "a question is on the screen";
    }
    if (web_uploading()) {
        return "a firmware or face upload is running";
    }
    return device->holds();
}


static void tick_cb(lv_timer_t *t) {
    (void) t;
    const int64_t now = esp_timer_get_time();
    if (face_down) {
        return;                          // dark until lifted
    }
    const char *hold = held();
    if (hold != NULL) {
        taskENTER_CRITICAL(&lock);
        activity_us = now;               // the time starts again once it ends
        taskEXIT_CRITICAL(&lock);
        light(hold, now);
        return;
    }
    taskENTER_CRITICAL(&lock);
    const int64_t idle_s = (now - activity_us) / 1000000;
    taskEXIT_CRITICAL(&lock);
    const int32_t off = off_seconds();
    if (off == 0) {
        light("the screen set to stay on", now);
        return;
    }
    if (state == STANDBY_AWAKE && idle_s >= off - DIM_S) {
        go(STANDBY_DIMMING, "nobody with her", now);
    } else if (state == STANDBY_DIMMING && idle_s >= off) {
        go(STANDBY_DARK, "nobody with her", now);
        dark_since_us = now;
        if (off % 60 == 0) {
            events_add_quiet("your screen went dark: nobody has been with you for %ld minute%s", (long) (off / 60),
                             off == 60 ? "" : "s");
        } else {
            events_add_quiet("your screen went dark: nobody has been with you for %ld seconds", (long) off);
        }
    }
}


static void do_face_down(void *arg) {
    const bool down = *(bool *) arg;
    const int64_t now = esp_timer_get_time();
    if (down == face_down) {
        return;
    }
    if (down) {
        face_down = true;
        go(STANDBY_DARK, "laid face down", now);
        dark_since_us = now;
        events_add_quiet("you were laid face down, and your screen went dark");
        return;
    }
    face_down = false;
    const int64_t min = (now - dark_since_us) / 60000000;
    taskENTER_CRITICAL(&lock);
    activity_us = now;
    taskEXIT_CRITICAL(&lock);
    go(STANDBY_AWAKE, "lifted", now);
    if (min >= 1) {
        events_add("you were lifted after %lld minute%s face down, and your screen lit", (long long) min,
                   min > 1 ? "s" : "");
    } else {
        events_add("you were lifted again, and your screen lit");
    }
}

void standby_face_down(bool down) {
    screen_run(do_face_down, &down, sizeof down);
}


static void do_start(void *arg) {
    (void) arg;
    lv_timer_create(tick_cb, TICK_MS, NULL);
    display_input_gate(standby_waking_touch);
}

void standby_start(const standby_device_t *d) {
    device = d;
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    since_us = activity_us = now;
    taskEXIT_CRITICAL(&lock);
    screen_run(do_start, NULL, 0);
}


standby_state_t standby_state(void) {
    return state;
}


int32_t standby_off_s(void) {
    return off_seconds();
}

bool standby_set_off_s(int32_t seconds) {
    nvs_handle_t h;
    if (seconds < 0 || nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        return false;
    }
    const bool ok = nvs_set_i32(h, NVS_OFF, seconds) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (ok) {
        off_s = seconds;
        standby_activity("the screen's time changed");
    }
    return ok;
}


void standby_frame(int64_t start_us) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (changes > 0) {
        change_t *c = &ring[(changes - 1) % KEPT];
        if (c->lit && !c->frame && start_us >= c->lit) {
            c->frame = now;
        }
    }
    taskEXIT_CRITICAL(&lock);
}


void standby_describe(char *out, size_t size) {
    taskENTER_CRITICAL(&lock);
    const standby_state_t s = state;
    const int64_t since = since_us, act = activity_us;
    char cause[48];
    memcpy(cause, activity_cause, sizeof cause);
    change_t last = changes ? ring[(changes - 1) % KEPT] : (change_t) {0};
    taskEXIT_CRITICAL(&lock);
    const int64_t now = esp_timer_get_time();
    const int32_t off = off_seconds();
    const long dark_in = off == 0 || s == STANDBY_DARK ? -1 : (long) (off - (now - act) / 1000000);
    snprintf(out, size, "{\"state\":\"%s\",\"for_s\":%lld,\"last_change\":\"%s\",\"off_after_s\":%ld,"
             "\"dark_in_s\":%ld,\"last_activity\":\"%s\",\"last_activity_s_ago\":%lld}",
             NAMES[s], (long long) ((now - since) / 1000000), last.cause[0] ? last.cause : "start", (long) off,
             dark_in < 0 ? -1 : dark_in, cause, (long long) ((now - act) / 1000000));
}


size_t standby_read(uint32_t from, char *out, size_t size, uint32_t *next) {
    size_t at = 0;
    taskENTER_CRITICAL(&lock);
    const uint32_t oldest = changes > KEPT ? changes - KEPT : 0, last = changes;
    taskEXIT_CRITICAL(&lock);
    uint32_t i = from < oldest ? oldest : from;
    for (; i < last; i++) {
        change_t c;
        taskENTER_CRITICAL(&lock);
        c = ring[i % KEPT];
        taskEXIT_CRITICAL(&lock);
        const long lit = c.lit ? (long) ((c.lit - c.at) / 1000) : -1;
        const long frame = c.frame ? (long) ((c.frame - c.at) / 1000) : -1;
        const int n = snprintf(out + at, size - at,
                               "{\"n\":%lu,\"at_ms\":%lld,\"from\":\"%s\",\"to\":\"%s\",\"cause\":\"%s\",\"lit\":%ld,"
                               "\"frame\":%ld}\n",
                               (unsigned long) i, (long long) (c.at / 1000), NAMES[c.from], NAMES[c.to], c.cause, lit,
                               frame);
        if (n < 0 || (size_t) n >= size - at) {
            break;
        }
        at += (size_t) n;
    }
    *next = i;
    return at;
}


// ---- The setting ------------------------------------------------------------------------------------------------

static const struct { const char *name; int32_t seconds; } OFFS[] = {
    {"Never", 0}, {"1 minute", 60}, {"2 minutes", 120}, {"5 minutes", 300}, {"10 minutes", 600},
    {"30 minutes", 1800}, {"1 hour", 3600},
};
#define N_OFFS (sizeof OFFS / sizeof OFFS[0])

int standby_off_choices(char *out, size_t size) { return SETTINGS_NAMES(OFFS, out, size); }

void standby_off_get(char *out, size_t size) {
    const int32_t s = off_seconds();
    for (size_t i = 0; i < N_OFFS; i++) {
        if (OFFS[i].seconds == s) {
            snprintf(out, size, "%s", OFFS[i].name);
            return;
        }
    }
    snprintf(out, size, "%ld seconds", (long) s);
}

bool standby_off_set(const char *value, char *err, size_t err_size) {
    for (size_t i = 0; i < N_OFFS; i++) {
        if (!strcmp(value, OFFS[i].name)) {
            if (!standby_set_off_s(OFFS[i].seconds)) {
                snprintf(err, err_size, "could not keep it");
                return false;
            }
            return true;
        }
    }
    snprintf(err, err_size, "one of the times offered");
    return false;
}


// ---- Over the network -------------------------------------------------------------------------------------------

static esp_err_t standby_get(httpd_req_t *req) {
    return web_lines_get(req, standby_read, 24 * 1024, "application/x-ndjson; charset=utf-8", "X-Standby-Next");
}

// To test the screen's states without hands and without waiting
static esp_err_t standby_post(httpd_req_t *req) {
    char value[8];
    if (web_query(req, "face_down", value, sizeof value)) {
        standby_face_down(value[0] == '1');
    } else if (web_query(req, "idle", value, sizeof value)) {
        taskENTER_CRITICAL(&lock);
        activity_us = esp_timer_get_time() - atoi(value) * 1000000LL;
        taskEXIT_CRITICAL(&lock);
    } else {
        return web_reply(req, "400 Bad Request", "text/plain", "face_down=1 or 0; or idle=<seconds>\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}

esp_err_t standby_web_start(void) {
    static const httpd_uri_t URIS[] = {
        {.uri = "/standby", .method = HTTP_GET, .handler = standby_get},
        {.uri = "/standby", .method = HTTP_POST, .handler = standby_post},
    };
    return web_add(URIS, sizeof URIS / sizeof URIS[0],
                   "GET  /standby?from=N            the screen's changes of state, a JSON line each: when (ms since start), to which\n"
                   "                                state, why, and for lighting the ms to the panel lit and to its first frame\n"
                   "POST /standby?idle=600          as if nobody had been with her for so many seconds, to test\n"
                   "POST /standby?face_down=1       as if she were laid face down (1) or lifted (0), to test\n");
}
