#include "events.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#define TAG "Events"
#define KEPT 32
#define WHAT 320        // a question of hers, quoted in its answer (questions.c), fits

// In PSRAM: internal RAM is kept for the stacks that need it (her task's)
typedef struct {
    time_t at;
    int64_t us;                     // esp_timer's time, for her round trip (ADR-012)
    bool quiet;                     // nobody was told (events_add_quiet)
    char what[WHAT];
} event_t;
EXT_RAM_BSS_ATTR static event_t ring[KEPT];
static uint32_t added;              // events since start: the next one's position
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static void (*on_add)(void);


static void add(bool tell, const char *fmt, va_list ap) {
    char what[WHAT];
    vsnprintf(what, sizeof what, fmt, ap);
    taskENTER_CRITICAL(&lock);
    ring[added % KEPT].at = time(NULL);
    ring[added % KEPT].us = esp_timer_get_time();
    ring[added % KEPT].quiet = !tell;
    memcpy(ring[added % KEPT].what, what, sizeof what);
    added++;
    taskEXIT_CRITICAL(&lock);
    ESP_LOGI(TAG, "{\"event\":\"%s\"%s}", what, tell ? "" : ",\"quiet\":true");
    if (tell && on_add != NULL) {
        on_add();
    }
}

void events_add(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    add(true, fmt, ap);
    va_end(ap);
}

void events_add_quiet(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    add(false, fmt, ap);
    va_end(ap);
}


// The events from `from` on, copied out; returns how many, from *first
static unsigned take(uint32_t from, uint32_t *first, uint32_t *next, event_t *out) {
    taskENTER_CRITICAL(&lock);
    const uint32_t oldest = added > KEPT ? added - KEPT : 0;
    *first = from < oldest ? oldest : from > added ? added : from;
    const unsigned n = added - *first;
    for (unsigned i = 0; i < n; i++) {
        out[i] = ring[(*first + i) % KEPT];
    }
    *next = added;
    taskEXIT_CRITICAL(&lock);
    return n;
}


size_t events_read(uint32_t from, char *out, size_t size, uint32_t *next) {
    EXT_RAM_BSS_ATTR static event_t got[KEPT];   // one reader at a time: the HTTP server's task
    uint32_t first;
    const unsigned n = take(from, &first, next, got);
    size_t at = 0;
    out[0] = '\0';
    for (unsigned i = 0; i < n; i++) {
        struct tm t;
        localtime_r(&got[i].at, &t);
        const int k = snprintf(out + at, size - at, "%02d:%02d:%02d %s\n", t.tm_hour, t.tm_min, t.tm_sec, got[i].what);
        if (k < 0 || at + (size_t) k >= size) {
            *next = first + i;      // the rest in the next read
            break;
        }
        at += (size_t) k;
    }
    return at;
}


bool events_sentence(uint32_t from, char *out, size_t size, uint32_t *next) {
    EXT_RAM_BSS_ATTR static event_t got[KEPT];   // her task's
    uint32_t first;
    const unsigned n = take(from, &first, next, got);
    if (n == 0) {
        return false;
    }
    size_t at = (size_t) snprintf(out, size, "[device] Something happened to you:");
    for (unsigned i = 0; i < n && at < size; i++) {
        struct tm t;
        localtime_r(&got[i].at, &t);
        at += (size_t) snprintf(out + at, size - at, "%s at %02d:%02d %s", i ? ";" : "", t.tm_hour, t.tm_min,
                                got[i].what);
    }
    if (at < size) {
        snprintf(out + at, size - at, ".");
    }
    return true;
}


int64_t events_told_at_us(uint32_t from) {
    int64_t us = 0;
    taskENTER_CRITICAL(&lock);
    const uint32_t oldest = added > KEPT ? added - KEPT : 0;
    for (uint32_t pos = from < oldest ? oldest : from; pos < added && us == 0; pos++) {
        if (!ring[pos % KEPT].quiet) {
            us = ring[pos % KEPT].us;
        }
    }
    taskEXIT_CRITICAL(&lock);
    return us;
}


void events_on_add(void (*fn)(void)) {
    on_add = fn;
}
