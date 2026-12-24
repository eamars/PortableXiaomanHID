#include "permission.h"

#include <stdio.h>
#include <string.h>

#include "events.h"
#include "her.h"
#include "nvs.h"
#include "questions.h"
#include "settings.h"

#define NVS_SPACE "permission"
#define ASK_S 60

typedef enum { OFF, ONCE, ALWAYS, STATES } state_t;
static const char *const NAMES[STATES] = {"Off", "Allow once", "Always allow"};

// The answers name what is allowed: the words above them are hers, and may not
#define ANSWERS 3
static void camera_decided(int answer);
static const struct {
    const char *kept, *setting, *use;
    const char *answers[ANSWERS];
    void (*decided)(int answer);
} OF[PERMISSIONS] = {
    [PERMISSION_CAMERA] = {"camera", "permission.camera", "look through the camera",
                           {"Allow the camera once", "Always allow the camera", "No"}, camera_decided},
};

static volatile state_t state[PERMISSIONS];
static struct {
    volatile bool open;             // her question is on the screen
    volatile bool refused;          // the last one was, or was not answered
    volatile uint32_t at;           // when so many messages had been written to her
} asked[PERMISSIONS];


void permission_start(void) {
    nvs_handle_t h;
    if (nvs_open(NVS_SPACE, NVS_READONLY, &h) != ESP_OK) {
        return;                     // none given yet
    }
    for (int i = 0; i < PERMISSIONS; i++) {
        uint8_t kept = OFF;
        nvs_get_u8(h, OF[i].kept, &kept);
        state[i] = kept < STATES ? kept : OFF;
    }
    nvs_close(h);
}


// On the settings' task: it writes flash
static bool set(permission_t what, const char *value, char *err, size_t err_size) {
    int to = 0;
    while (to < STATES && strcmp(value, NAMES[to]) != 0) {
        to++;
    }
    if (to == STATES) {
        snprintf(err, err_size, "one of the choices offered");
        return false;
    }
    state[what] = to;
    nvs_handle_t h;
    if (nvs_open(NVS_SPACE, NVS_READWRITE, &h) != ESP_OK) {
        snprintf(err, err_size, "could not keep it");
        return false;
    }
    const bool kept = nvs_set_u8(h, OF[what].kept, (uint8_t) to) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!kept) {
        snprintf(err, err_size, "could not keep it");
    }
    return kept;
}


// From any task: it holds from now on, and is kept a moment later
static void change(permission_t what, state_t to) {
    state[what] = to;
    settings_change(OF[what].setting, NAMES[to], NULL);
}


bool permission_given(permission_t what) {
    return state[what] != OFF;
}


void permission_used(permission_t what) {
    if (state[what] == ONCE) {
        change(what, OFF);
    }
}


static void decided(permission_t what, int answer) {
    const char *use = OF[what].use;
    asked[what].open = false;       // before she is told: she may ask again at once
    if (answer == 0 || answer == 1) {
        change(what, answer == 0 ? ONCE : ALWAYS);
        events_add(answer == 0 ? "someone answered on the screen that you may %s, once: now, if you still want to"
                               : "someone answered on the screen that you may always %s, without asking", use);
    } else {
        asked[what].at = her_messages();
        asked[what].refused = true;
        events_add(answer == 2 ? "someone answered No on the screen: you may not %s, and do not ask again before they write to you"
                               : "nobody answered whether you may %s, so you may not; do not ask again before someone writes to you",
                   use);
    }
}


bool permission_ask(permission_t what, const char *words, char *out, size_t size) {
    if (asked[what].open) {
        snprintf(out, size, "Your question is on the screen already; the answer comes as something that happens to you.");
        return false;
    }
    if (asked[what].refused && asked[what].at == her_messages()) {
        snprintf(out, size, "You may not %s, and nobody has written to you since you last asked: do not ask again now.", OF[what].use);
        return false;
    }
    char err[128];
    asked[what].refused = false;
    asked[what].open = true;
    if (questions_ask_here(words, OF[what].answers, ANSWERS, ASK_S, OF[what].decided, err, sizeof err) == 0) {
        asked[what].open = false;
        snprintf(out, size, "You have no permission to %s, and your question could not be shown: %s.", OF[what].use, err);
        return false;
    }
    snprintf(out, size, "You have no permission to %s yet. Your words are on the screen now, for %d s, with the answers %s, %s "
             "and %s; the answer comes as something that happens to you.", OF[what].use, ASK_S, OF[what].answers[0],
             OF[what].answers[1], OF[what].answers[2]);
    return true;
}


int permission_choices(char *out, size_t size) { return SETTINGS_LIST(NAMES, out, size); }

void permission_all_off(void) {
    char err[48];
    for (int i = 0; i < PERMISSIONS; i++) {
        set(i, NAMES[OFF], err, sizeof err);
    }
}


// ---- The camera ----

static void camera_decided(int answer) { decided(PERMISSION_CAMERA, answer); }
void permission_camera_get(char *out, size_t size) { snprintf(out, size, "%s", NAMES[state[PERMISSION_CAMERA]]); }
bool permission_camera_set(const char *v, char *err, size_t n) { return set(PERMISSION_CAMERA, v, err, n); }
