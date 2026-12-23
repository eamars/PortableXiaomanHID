#include "settings.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "face_pack.h"
#include "her_face.h"
#include "firmware.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "her.h"
#include "shared_cfg.h"
#include "wifi.h"

static const settings_device_t *device;
static const setting_t *all;        // the shared ones, then the device's own
static size_t all_n;

// ------------------------------------------------------------------------------------------------ choices
int settings_names(const char *const *first, size_t stride, size_t n, char *out, size_t size) {
    size_t at = 0;
    int count = 0;
    for (size_t i = 0; i < n; i++) {
        const char *name = *(const char *const *) ((const char *) first + i * stride);
        const size_t len = strlen(name);
        if (at + len + 2 > size) {
            break;
        }
        memcpy(out + at, name, len + 1);
        at += len + 1;
        count++;
    }
    if (size) {
        out[at] = '\0';
    }
    return count;
}

// ------------------------------------------------------------------------------------------------ her
static void agent_get(char *out, size_t size) {
    snprintf(out, size, "%s", her_on() ? "on" : "off");
}

static bool agent_set(const char *value, char *err, size_t err_size) {
    if (strcmp(value, "on") != 0 && strcmp(value, "off") != 0) {
        snprintf(err, err_size, "on or off");
        return false;
    }
    her_set_on(!strcmp(value, "on"));
    return true;
}

static void url_get(char *out, size_t size) { her_engine_url(out, size); }
static bool url_set(const char *v, char *err, size_t n) { return her_set_engine_url(v, err, n); }
static void key_get(char *out, size_t size) { her_engine_key_state(out, size); }
static bool key_set(const char *v, char *err, size_t n) { return her_set_engine_key(v, err, n); }
static void window_get(char *out, size_t size) { her_setting("window", out, size); }
static bool window_set(const char *v, char *err, size_t n) { return her_set_window(v, err, n); }

// Her quiet time before she sums up her conversation, by name
static const struct {
    const char *name;
    int seconds;
} QUIET[] = {{"Never", 0}, {"5 minutes", 300}, {"10 minutes", 600}, {"20 minutes", 1200}, {"30 minutes", 1800},
             {"1 hour", 3600}, {"3 hours", 10800}};
#define N_QUIET (sizeof QUIET / sizeof QUIET[0])

static int quiet_choices(char *out, size_t size) { return SETTINGS_NAMES(QUIET, out, size); }

static void quiet_get(char *out, size_t size) {
    char v[16];
    her_setting("quiet_s", v, sizeof v);
    const int s = v[0] ? atoi(v) : 600;
    for (size_t i = 0; i < N_QUIET; i++) {
        if (QUIET[i].seconds == s) {
            snprintf(out, size, "%s", QUIET[i].name);
            return;
        }
    }
    snprintf(out, size, "%d minutes", s / 60);
}

static bool quiet_set(const char *v, char *err, size_t n) {
    for (size_t i = 0; i < N_QUIET; i++) {
        if (!strcmp(v, QUIET[i].name)) {
            char s[12];
            snprintf(s, sizeof s, "%d", QUIET[i].seconds);
            return her_set_setting("quiet_s", s, err, n);
        }
    }
    snprintf(err, n, "one of the times offered");
    return false;
}

// Her thinking effort, by name; her engine's own when none is sent
static const struct {
    const char *name, *value;
} EFFORT[] = {{"Her engine's own", ""}, {"Low", "low"}, {"Medium", "medium"}, {"High", "high"},
              {"Extra high", "xhigh"}, {"Max", "max"}};
#define N_EFFORT (sizeof EFFORT / sizeof EFFORT[0])

static int effort_choices(char *out, size_t size) { return SETTINGS_NAMES(EFFORT, out, size); }

static void effort_get(char *out, size_t size) {
    char v[16];
    her_setting("effort", v, sizeof v);
    for (size_t i = 0; i < N_EFFORT; i++) {
        if (!strcmp(v, EFFORT[i].value)) {
            snprintf(out, size, "%s", EFFORT[i].name);
            return;
        }
    }
    snprintf(out, size, "%s", v);
}

static bool effort_set(const char *v, char *err, size_t n) {
    for (size_t i = 0; i < N_EFFORT; i++) {
        if (!strcmp(v, EFFORT[i].name)) {
            return her_set_setting("effort", EFFORT[i].value, err, n);
        }
    }
    snprintf(err, n, "one of the efforts offered");
    return false;
}

static void model_get(char *out, size_t size) { her_setting("model", out, size); }
static bool model_set(const char *v, char *err, size_t n) { return her_set_setting("model", v, err, n); }

// Where her face comes with her character, only those who have one there are offered
static int character_choices(char *out, size_t size) {
    int n = her_characters(out, size), kept = 0;
    if (device->has_face == NULL) {
        return n;
    }
    char *to = out;
    for (const char *from = out; n > 0; n--) {
        const size_t len = strlen(from) + 1;
        if (device->has_face(from)) {
            memmove(to, from, len);
            to += len;
            kept++;
        }
        from += len;
    }
    *to = '\0';
    return kept;
}

static void character_get(char *out, size_t size) { her_character(out, size); }

static bool character_set(const char *v, char *err, size_t n) {
    if (device->has_face != NULL && !device->has_face(v)) {
        snprintf(err, n, "%s has no face here", v);
        return false;
    }
    if (!her_set_character(v, err, n)) {
        return false;
    }
    if (device->put_on_face != NULL) {
        device->put_on_face(v);
    }
    return true;
}

// Whose face the unit wears (her face pack's name: "claude"), and whether it is her character's (ADR-011)
static void face_get(char *out, size_t size) {
    const char *pack = face_pack_text("name");
    char who[48];
    her_character(who, sizeof who);
    if (pack == NULL || !pack[0]) {
        snprintf(out, size, "No face uploaded");
        return;
    }
    char face[32];
    snprintf(face, sizeof face, "%s", pack);
    face[0] = (char) toupper((unsigned char) face[0]);
    if (!strncasecmp(who, pack, strlen(pack))) {
        snprintf(out, size, "Hers");
    } else {
        snprintf(out, size, "%s's, until %s's face is uploaded", face, who);
    }
}

// The time zones offered, by name, with the POSIX form her clock takes
static const struct {
    const char *name, *posix;
} ZONES[] = {
    {"New Zealand", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
    {"Australia: Sydney, Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Australia: Brisbane", "AEST-10"},
    {"Japan, Korea", "JST-9"},
    {"China, Singapore, Perth", "CST-8"},
    {"India", "IST-5:30"},
    {"Central Europe", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"United Kingdom, Ireland", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"UTC", "UTC0"},
    {"US Eastern", "EST5EDT,M3.2.0,M11.1.0"},
    {"US Central", "CST6CDT,M3.2.0,M11.1.0"},
    {"US Mountain", "MST7MDT,M3.2.0,M11.1.0"},
    {"US Pacific", "PST8PDT,M3.2.0,M11.1.0"},
};
#define N_ZONES (sizeof ZONES / sizeof ZONES[0])

static int zone_choices(char *out, size_t size) { return SETTINGS_NAMES(ZONES, out, size); }

static void zone_get(char *out, size_t size) {
    char posix[64];
    her_zone(posix, sizeof posix);
    for (size_t i = 0; i < N_ZONES; i++) {
        if (!strcmp(posix, ZONES[i].posix)) {
            snprintf(out, size, "%s", ZONES[i].name);
            return;
        }
    }
    snprintf(out, size, "%s", posix[0] ? posix : "UTC");   // one set from the computer, not in the list
}

static bool zone_set(const char *value, char *err, size_t err_size) {
    for (size_t i = 0; i < N_ZONES; i++) {
        if (!strcmp(value, ZONES[i].name)) {
            return her_set_zone(ZONES[i].posix, err, err_size);
        }
    }
    snprintf(err, err_size, "not a time zone in the list");
    return false;
}

// ------------------------------------------------------------------------------------------------ wi-fi
static void wifi_state_get(char *out, size_t size) { wifi_state(out, size); }
static void wifi_name_get(char *out, size_t size) { snprintf(out, size, "%s.local", wifi_name()); }
static void wifi_address_get(char *out, size_t size) { wifi_address(out, size); }
static void wifi_on_get(char *out, size_t size) { snprintf(out, size, "%s", wifi_on() ? "on" : "off"); }

static bool wifi_on_set(const char *value, char *err, size_t err_size) {
    if (strcmp(value, "on") != 0 && strcmp(value, "off") != 0) {
        snprintf(err, err_size, "on or off");
        return false;
    }
    wifi_set_on(!strcmp(value, "on"));
    return true;
}

static bool forget_set(const char *value, char *err, size_t err_size) {
    (void) value, (void) err, (void) err_size;
    wifi_forget();
    return true;
}

// ------------------------------------------------------------------------------------------------ for a device's own page
void settings_version(char *out, size_t size) {
    snprintf(out, size, "%s", esp_app_get_description()->version);
}

bool settings_restart(const char *value, char *err, size_t err_size) {
    (void) value, (void) err, (void) err_size;
    firmware_restart_soon();
    return true;
}

// What she wears (ADR-013): an outfit, what she wears on her head and her makeup, of her face's wardrobe. Put on by
// this task: it copies them out of flash
static int outfit_choices(char *out, size_t size) { return her_face_wardrobe_items(WEAR_OUTFIT, out, size); }
static int accessory_choices(char *out, size_t size) { return her_face_wardrobe_items(WEAR_ACCESSORY, out, size); }
static int makeup_choices(char *out, size_t size) { return her_face_wardrobe_items(WEAR_MAKEUP, out, size); }

static void outfit_get(char *out, size_t size) {
    if (!her_face_worn(WEAR_OUTFIT, out, size)) {
        snprintf(out, size, "Her own clothes (her face has no wardrobe)");
    }
}

static void worn_or_none(wear_kind_t kind, char *out, size_t size) {
    if (!her_face_worn(kind, out, size) || !out[0]) {
        snprintf(out, size, "none");
    }
}

static void accessory_get(char *out, size_t size) { worn_or_none(WEAR_ACCESSORY, out, size); }
static void makeup_get(char *out, size_t size) { worn_or_none(WEAR_MAKEUP, out, size); }

static bool wear_set(wear_kind_t kind, const char *v, char *err, size_t n) {
    char list[512];
    const int count = her_face_wardrobe_items(kind, list, sizeof list);
    const char *o = list;
    for (int i = 0; i < count; i++, o += strlen(o) + 1) {
        if (!strcmp(o, v)) {
            return her_face_wear(kind, v, settings_changed_by(), err, n);
        }
    }
    snprintf(err, n, count ? "not one of hers" : "her face has no wardrobe");
    return false;
}

static bool outfit_set(const char *v, char *err, size_t n) { return wear_set(WEAR_OUTFIT, v, err, n); }
static bool accessory_set(const char *v, char *err, size_t n) { return wear_set(WEAR_ACCESSORY, v, err, n); }
static bool makeup_set(const char *v, char *err, size_t n) { return wear_set(WEAR_MAKEUP, v, err, n); }

// ------------------------------------------------------------------------------------------------ the table
static const setting_t SHARED[] = {
    {"her.agent", "Her", "Her agent", "On: she answers what happens to her and the chat. Off: nothing on the unit "
     "answers them, for another agent to drive her", SETTING_SWITCH, false, NULL, agent_get, agent_set, NULL},
    {"her.character", "Her", "Character", "Whose character she runs (her face is uploaded with her)", SETTING_CHOICE,
     true, character_choices, character_get, character_set, NULL},
    {"wardrobe.outfit", "Her", "Outfit", "What she wears, of her face's wardrobe", SETTING_CHOICE, false,
     outfit_choices, outfit_get, outfit_set, NULL},
    {"wardrobe.accessory", "Her", "On her head", "What she wears in her hair, of her face's wardrobe", SETTING_CHOICE,
     false, accessory_choices, accessory_get, accessory_set, NULL},
    {"wardrobe.makeup", "Her", "Makeup", "Her makeup, of her face's wardrobe", SETTING_CHOICE, false, makeup_choices,
     makeup_get, makeup_set, NULL},
    {"her.face", "Her", "Face", "Whose face the unit wears (uploaded with xh.py face)", SETTING_STATUS, false, NULL,
     face_get, NULL, NULL},
    {"her.tz", "Her", "Time zone", "The local time she reads", SETTING_CHOICE, false, zone_choices, zone_get,
     zone_set, NULL},
    {"her.url", "Her", "Engine URL", "Where her engine answers, as Anthropic's Messages API: a computer at home "
     "(http://192.168.1.10:1919/v1/messages) or a service (https://api.anthropic.com/v1/messages)", SETTING_TEXT, true,
     NULL, url_get, url_set, NULL},
    {"her.key", "Her", "Engine key", "The API key of the engine at her URL (each engine keeps its own), kept on the unit and never shown; empty clears it",
     SETTING_SECRET, true, NULL, key_get, key_set, "Change her engine's key?"},
    {"her.model", "Her", "Engine model", "The model she runs on", SETTING_TEXT, true, NULL, model_get, model_set, NULL},
    {"her.window", "Her", "Context window", "How much her engine's model holds, in tokens: her conversation is summed "
     "up before it would not fit", SETTING_NUMBER, true, NULL, window_get, window_set, NULL},
    {"her.quiet", "Her", "Quiet time", "How long she waits, quiet, before she sums up her conversation (Never: only "
     "when it is full or asked)", SETTING_CHOICE, false, quiet_choices, quiet_get, quiet_set, NULL},
    {"her.effort", "Her", "Thinking effort", "How hard she thinks before she answers, if her engine takes it",
     SETTING_CHOICE, false, effort_choices, effort_get, effort_set, NULL},
    {"wifi.state", "Wi-Fi", "Status", "Its network", SETTING_STATUS, false, NULL, wifi_state_get, NULL, NULL},
    {"wifi.name", "Wi-Fi", "Name", "Where a computer or phone on the network reaches it", SETTING_STATUS, false,
     NULL, wifi_name_get, NULL, NULL},
    {"wifi.address", "Wi-Fi", "Address", "Its address on the network", SETTING_STATUS, false, NULL, wifi_address_get,
     NULL, NULL},
    {"wifi.on", "Wi-Fi", "Wi-Fi", "Off: no agent and no remote control until it is on again (on the device)",
     SETTING_SWITCH, true, NULL, wifi_on_get, wifi_on_set,
     "Wi-Fi %s? Off, her agent and the remote control stop until it is turned on here again."},
    {"wifi.forget", "Wi-Fi", "Forget network", "Restarts waiting to be set up again with the QR code",
     SETTING_ACTION, true, NULL, NULL, forget_set,
     "Forget the network? She restarts waiting to be set up again with the QR code."},
};

const setting_t *settings_all(size_t *count) {
    *count = all_n;
    return all;
}

const setting_t *settings_find(const char *key) {
    for (size_t i = 0; i < all_n; i++) {
        if (!strcmp(all[i].key, key)) {
            return &all[i];
        }
    }
    return NULL;
}

// The table as this device has it: no row for whose face she wears where that is her character's always
static void make_table(void) {
    const size_t shared = sizeof SHARED / sizeof SHARED[0];
    setting_t *t = heap_caps_malloc((shared + device->own_count) * sizeof *t, HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    if (t == NULL) {
        return;
    }
    for (size_t i = 0; i < shared; i++) {
        if (device->has_face == NULL || strcmp(SHARED[i].key, "her.face") != 0) {
            t[all_n] = SHARED[i];
            if (device->put_on_face != NULL && strcmp(SHARED[i].key, "her.character") == 0) {
                t[all_n].ask = "Change to %s? Her face changes with her: she starts again.";
            }
            all_n++;
        }
    }
    memcpy(&t[all_n], device->own, device->own_count * sizeof *t);
    all_n += device->own_count;
    all = t;
}

// ------------------------------------------------------------------------------------------------ changing one
// Every change, from the device's pages or the browser, is made by one task, the settings' own: changes are stored in
// flash (NVS, her storage), and a task that writes flash must have its stack in internal RAM, which the screen's task
// has not (its stack is in PSRAM: a change made there restarted the unit). One task also keeps two changes from
// writing the same file at once
#define CHANGES 4
#define VALUE_BYTES 128
#define WAIT_MS 10000
#define TASK_STACK 4096   // about 2.5 KB used at most (a character change, measured with /tasks)

typedef struct {
    const setting_t *s;
    char value[VALUE_BYTES];
    char by[32];                  // who changes it, in words ("" for the owner on a settings page)
    TaskHandle_t waiter;          // NULL: nobody waits for the result
    settings_done_t done;         // told the result; NULL: nobody
    bool ok;
    char err[96];
    int refs;                     // the waiter and the task: whichever is last frees it
} change_t;

static QueueHandle_t changes;

static void release(change_t *c) {
    if (__atomic_sub_fetch(&c->refs, 1, __ATOMIC_ACQ_REL) == 0) {
        free(c);
    }
}

static const char *changing_by = "";    // the change being made's `by`, while its setter runs (this task only)

const char *settings_changed_by(void) {
    return changing_by;
}

static void settings_task(void *arg) {
    (void) arg;
    for (;;) {
        change_t *c;
        xQueueReceive(changes, &c, portMAX_DELAY);
        changing_by = c->by;
        c->ok = c->s->set(c->value, c->err, sizeof c->err);
        changing_by = "";
        if (!c->ok) {
            ESP_LOGW("Settings", "%s = %s refused: %s", c->s->key, c->s->kind == SETTING_SECRET ? "(hidden)" : c->value, c->err);
        }
        if (c->done != NULL) {
            c->done(c->ok, c->err);
        }
        if (c->waiter != NULL) {
            xTaskNotifyGive(c->waiter);
        }
        release(c);
    }
}

void settings_start(const settings_device_t *this_device) {
    device = this_device;
    make_table();
    changes = xQueueCreate(CHANGES, sizeof(change_t *));
    // Its stack in internal RAM (it writes flash); below the screen and the remote control (ADR-010)
    xTaskCreatePinnedToCoreWithCaps(settings_task, "settings", TASK_STACK, NULL, PRIO_BACKGROUND, NULL, tskNO_AFFINITY,
                                    MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

static bool queue_change(const char *key, const char *value, const char *by, bool wait, settings_done_t done, char *err,
                         size_t err_size) {
    const setting_t *s = settings_find(key);
    if (s == NULL || s->set == NULL) {
        snprintf(err, err_size, s ? "%s is read only" : "no setting %s", key);
        return false;
    }
    if (strlen(value) >= VALUE_BYTES) {
        snprintf(err, err_size, "too long");
        return false;
    }
    change_t *c = heap_caps_calloc(1, sizeof *c, HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    if (c == NULL || changes == NULL) {
        free(c);
        snprintf(err, err_size, "not ready");
        return false;
    }
    c->s = s;
    snprintf(c->value, sizeof c->value, "%s", value);
    snprintf(c->by, sizeof c->by, "%s", by ? by : "");
    c->waiter = wait ? xTaskGetCurrentTaskHandle() : NULL;
    c->refs = wait ? 2 : 1;
    c->done = done;
    if (wait) {
        ulTaskNotifyTake(pdTRUE, 0);   // no stale notification counts as this answer
    }
    if (xQueueSend(changes, &c, pdMS_TO_TICKS(1000)) != pdTRUE) {
        free(c);
        snprintf(err, err_size, "busy");
        return false;
    }
    if (!wait) {
        return true;
    }
    const bool answered = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(WAIT_MS)) != 0;
    const bool ok = answered && c->ok;
    snprintf(err, err_size, "%s", answered ? c->err : "no answer in time");
    release(c);
    return ok;
}

bool settings_set(const char *key, const char *value, char *err, size_t err_size) {
    return queue_change(key, value, NULL, true, NULL, err, err_size);
}

bool settings_set_by(const char *key, const char *value, const char *by, char *err, size_t err_size) {
    return queue_change(key, value, by, true, NULL, err, err_size);
}

bool settings_dress(const char *kind, const char *item, char *err, size_t err_size) {
    char key[24];
    snprintf(key, sizeof key, "wardrobe.%s", kind);
    return settings_set_by(key, item, "you", err, err_size);
}

void settings_change(const char *key, const char *value, settings_done_t done) {
    char err[96];
    if (!queue_change(key, value, NULL, false, done, err, sizeof err)) {
        ESP_LOGW("Settings", "%s not changed: %s", key, err);
        if (done != NULL) {
            done(false, err);
        }
    }
}
