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


// Text that was cut ends on a whole character: half of one makes a message her engine may refuse
static void end_on_a_character(char *s) {
    const size_t n = strlen(s);
    size_t lead = n;        // the last character's first byte
    while (lead > 0 && ((unsigned char) s[lead - 1] & 0xC0) == 0x80) {
        lead--;
    }
    if (lead == 0) {
        return;
    }
    const unsigned char c = (unsigned char) s[lead - 1];
    const size_t needs = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (n - (lead - 1) < needs) {
        s[lead - 1] = '\0';
    }
}


static void add(bool tell, const char *fmt, va_list ap) {
    char what[WHAT];
    if (vsnprintf(what, sizeof what, fmt, ap) >= (int) sizeof what) {
        end_on_a_character(what);
    }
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
    unsigned told = 0;
    for (; told < n; told++) {
        struct tm t;
        localtime_r(&got[told].at, &t);
        const int k = snprintf(out + at, size - at, "%s at %02d:%02d %s", told ? ";" : "", t.tm_hour, t.tm_min,
                               got[told].what);
        if (k < 0 || at + (size_t) k + 2 > size) {      // with its closing "." and the end
            if (told > 0) {
                out[at] = '\0';     // it does not fit with those before it: it and the rest are the next sentence
                break;
            }
            end_on_a_character(out);    // one too long for any sentence: cut, so the feed moves on
            at = strlen(out);
            told = 1;
            break;
        }
        at += (size_t) k;
    }
    *next = first + told;
    if (at + 1 < size) {
        snprintf(out + at, size - at, ".");
    }
    return true;
}


int64_t events_newest_us(void) {
    taskENTER_CRITICAL(&lock);
    const int64_t us = added > 0 ? ring[(added - 1) % KEPT].us : 0;
    taskEXIT_CRITICAL(&lock);
    return us;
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
