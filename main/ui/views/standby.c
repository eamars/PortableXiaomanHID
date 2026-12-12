#include "standby.h"

#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "events.h"
#include "face_view.h"
#include "freertos/FreeRTOS.h"
#include "lvgl_display.h"
#include "screen.h"

#define TAG "Standby"
#define KEPT 32

typedef struct {
    int64_t at;          // the cause (µs)
    int64_t lit;         // lighting: the panel on again
    int64_t frame;       // lighting: the first frame drawn after it
    standby_state_t to;
    char cause[48];
} change_t;

static const char *const NAMES[] = {"awake", "dark"};

EXT_RAM_BSS_ATTR static change_t ring[KEPT];
static uint32_t changes;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static standby_state_t state = STANDBY_AWAKE;
static int64_t since_us;
static bool face_down;
static int64_t dark_since_us;


// On the screen's task: to the new state, for the cause given (its words also go into the change's record)
static void go(standby_state_t to, const char *cause, int64_t at) {
    if (to == state) {
        return;
    }
    change_t c = {.at = at, .to = to};
    snprintf(c.cause, sizeof c.cause, "%s", cause);
    if (to == STANDBY_DARK) {
        face_view_set_dark(true);
        display_dark(true);
    } else {
        display_dark(false);
        c.lit = esp_timer_get_time();
        face_view_set_dark(false);
    }
    taskENTER_CRITICAL(&lock);
    ring[changes % KEPT] = c;
    changes++;
    state = to;
    since_us = esp_timer_get_time();
    taskEXIT_CRITICAL(&lock);
    ESP_LOGI(TAG, "{\"screen\":\"%s\",\"why\":\"%s\"}", NAMES[to], cause);
}


static void do_face_down(void *arg) {
    const bool down = *(bool *) arg;
    const int64_t now = esp_timer_get_time();
    if (down == face_down) {
        return;
    }
    face_down = down;
    if (down) {
        go(STANDBY_DARK, "laid face down", now);
        dark_since_us = now;
        events_add_quiet("you were laid face down, and your screen went dark");
    } else if (state == STANDBY_DARK) {
        const int64_t min = (now - dark_since_us) / 60000000;
        go(STANDBY_AWAKE, "lifted", now);
        if (min >= 1) {
            events_add("you were lifted after %lld minute%s face down, and your screen lit", (long long) min,
                       min > 1 ? "s" : "");
        } else {
            events_add("you were lifted again, and your screen lit");
        }
    }
}

void standby_face_down(bool down) {
    screen_run(do_face_down, &down, sizeof down);
}


void standby_start(void) {
    since_us = esp_timer_get_time();
}


standby_state_t standby_state(void) {
    return state;
}


void standby_frame(int64_t start_us) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (changes > 0) {
        change_t *c = &ring[(changes - 1) % KEPT];
        if (c->to == STANDBY_AWAKE && c->lit && !c->frame && start_us >= c->lit) {
            c->frame = now;
        }
    }
    taskEXIT_CRITICAL(&lock);
}


void standby_describe(char *out, size_t size) {
    taskENTER_CRITICAL(&lock);
    const standby_state_t s = state;
    const int64_t since = since_us;
    change_t last = changes ? ring[(changes - 1) % KEPT] : (change_t) {0};
    taskEXIT_CRITICAL(&lock);
    snprintf(out, size, "{\"state\":\"%s\",\"for_s\":%lld,\"last_change\":\"%s\"}", NAMES[s],
             (long long) ((esp_timer_get_time() - since) / 1000000), last.cause[0] ? last.cause : "start");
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
                               "{\"n\":%lu,\"at_ms\":%lld,\"to\":\"%s\",\"cause\":\"%s\",\"lit\":%ld,\"frame\":%ld}\n",
                               (unsigned long) i, (long long) (c.at / 1000), NAMES[c.to], c.cause, lit, frame);
        if (n < 0 || (size_t) n >= size - at) {
            break;
        }
        at += (size_t) n;
    }
    *next = i;
    return at;
}
