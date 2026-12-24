#include "rtt.h"

#include <stdio.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

#define KEPT 64

typedef struct {
    int64_t asked, applied, frame;     // µs; 0: not yet
} mark_t;

typedef struct {
    char cause[8];
    char what[64];
    char face[24];
    bool dark;                         // the screen was dark when it happened
    bool answered;
    int64_t at, begin, token, end;     // µs
    int64_t came, written, said;       // her words: the first and the last from her engine, the last printed
    mark_t show[RTT_SHOWS];
} rec_t;

EXT_RAM_BSS_ATTR static rec_t ring[KEPT];
static uint32_t added;                 // records begun since start
static bool open;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;

static rec_t *cur(void) { return &ring[(added - 1) % KEPT]; }


void rtt_begin(const char *cause, const char *what, int64_t at_us, bool dark) {
    rec_t r = {.at = at_us, .begin = esp_timer_get_time(), .dark = dark};
    snprintf(r.cause, sizeof r.cause, "%s", cause);
    snprintf(r.what, sizeof r.what, "%s", what);
    taskENTER_CRITICAL(&lock);
    ring[added % KEPT] = r;
    added++;
    open = true;
    taskEXIT_CRITICAL(&lock);
}

void rtt_token(void) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (open && cur()->token == 0) {
        cur()->token = now;
    }
    taskEXIT_CRITICAL(&lock);
}

void rtt_word(void) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (open) {
        cur()->came = cur()->came ? cur()->came : now;
        cur()->written = now;
    }
    taskEXIT_CRITICAL(&lock);
}

void rtt_said(void) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (added > 0 && cur()->came) {
        cur()->said = now;
    }
    taskEXIT_CRITICAL(&lock);
}

void rtt_ask(rtt_show_t show, const char *name) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (open && cur()->show[show].asked == 0) {
        cur()->show[show].asked = now;
        if (show == RTT_FACE && name != NULL) {
            snprintf(cur()->face, sizeof cur()->face, "%s", name);
        }
    }
    taskEXIT_CRITICAL(&lock);
}

void rtt_applied(rtt_show_t show) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (added > 0) {
        mark_t *m = &cur()->show[show];
        if (m->asked && !m->applied) {
            m->applied = now;
        }
    }
    taskEXIT_CRITICAL(&lock);
}

void rtt_frame(int64_t start_us) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (added > 0) {
        for (int i = 0; i < RTT_SHOWS; i++) {
            mark_t *m = &cur()->show[i];
            if (m->applied && !m->frame && start_us >= m->applied) {
                m->frame = now;
            }
        }
    }
    taskEXIT_CRITICAL(&lock);
}

void rtt_end(bool answered) {
    const int64_t now = esp_timer_get_time();
    taskENTER_CRITICAL(&lock);
    if (open) {
        cur()->end = now;
        cur()->answered = answered;
        open = false;
    }
    taskEXIT_CRITICAL(&lock);
}


// ms from the event, or -1 for never
static long ms(int64_t t, int64_t at) { return t ? (long) ((t - at) / 1000) : -1; }

size_t rtt_read(uint32_t from, char *out, size_t size, uint32_t *next) {
    size_t at = 0;
    taskENTER_CRITICAL(&lock);
    const uint32_t oldest = added > KEPT ? added - KEPT : 0, last = added;
    taskEXIT_CRITICAL(&lock);
    uint32_t i = from < oldest ? oldest : from;
    for (; i < last; i++) {
        rec_t r;
        taskENTER_CRITICAL(&lock);
        r = ring[i % KEPT];
        taskEXIT_CRITICAL(&lock);
        if (r.end == 0 && i == last - 1) {
            break;                       // still running: read it next time
        }
        char what[80];
        size_t k = 0;
        for (const char *p = r.what; *p && k + 2 < sizeof what; p++) {
            if (*p == '"' || *p == '\\') what[k++] = '\\';
            what[k++] = (*p == '\n' || *p == '\t') ? ' ' : *p;
        }
        what[k] = '\0';
        static const char *names[RTT_SHOWS] = {"think", "face", "words"};
        char shows[3][96];
        for (int s = 0; s < RTT_SHOWS; s++) {
            snprintf(shows[s], sizeof shows[s], "\"%s\":{\"asked\":%ld,\"applied\":%ld,\"frame\":%ld}", names[s],
                     ms(r.show[s].asked, r.at), ms(r.show[s].applied, r.at), ms(r.show[s].frame, r.at));
        }
        const int n = snprintf(out + at, size - at,
                               "{\"n\":%lu,\"cause\":\"%s\",\"what\":\"%s\",\"dark\":%s,\"begin\":%ld,\"token\":%ld,"
                               "%s,%s,%s,\"came\":%ld,\"written\":%ld,\"said\":%ld,\"face_name\":\"%s\",\"end\":%ld,\"answered\":%s}\n",
                               (unsigned long) i, r.cause, what, r.dark ? "true" : "false", ms(r.begin, r.at),
                               ms(r.token, r.at), shows[0], shows[1], shows[2], ms(r.came, r.at), ms(r.written, r.at),
                               ms(r.said, r.at), r.face, ms(r.end, r.at),
                               r.answered ? "true" : "false");
        if (n < 0 || (size_t) n >= size - at) {
            break;
        }
        at += (size_t) n;
    }
    *next = i;
    return at;
}
