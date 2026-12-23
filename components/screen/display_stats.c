#include "display_stats.h"

#include <stdio.h>

#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "src/indev/lv_indev_private.h"   // an input's own read (lv_indev_t.read_cb), which the probe wraps

// ---- What each refresh costs: counted in the LVGL task, taken by any task ------------------------------------

typedef struct {
    int64_t window_start_us;
    uint32_t refreshes;
    uint64_t refresh_us_total;
    uint32_t refresh_us_max;
    uint32_t renders;
    uint64_t render_us_total;
    uint32_t render_us_max;
    uint64_t flushed_px;
    uint32_t flushed_max_px;
    uint32_t full_flushes;
    uint32_t touch_reads;
    uint64_t touch_wait_us_total;
    uint32_t touch_wait_us_max;
    uint32_t answers;
    uint64_t answer_us_total;
    uint32_t answer_us_max;
    uint32_t unanswered;
    uint32_t stretch_us_max;
    uint32_t long_stretches;
    uint64_t flush_call_us;         // inside the flush callback (copies into the staging buffers, queuing the bus)
    uint64_t flush_wait_us;         // LVGL waiting for a flush to end before it reuses its buffer
    uint32_t flush_calls;
} stats_acc_t;

static stats_acc_t acc;
static portMUX_TYPE acc_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t refresh_start_us, render_start_us, flush_call_start_us, flush_wait_start_us;
static uint32_t refresh_px;

// ---- How soon the screen answers a finger (ADR-010) -----------------------------------------------------------
// A touch is timed from the moment the finger came (the touch chip's interrupt, or the remote control's finger): how
// long it waited before the screen's task read it, and, for a press, until the end of the first refresh after that
// read which drew something (on a page, the pressed button; on her face, whatever drew next). A heartbeat on the
// screen's task every HEARTBEAT_MS says how long it went without being free to read a touch.
#define HEARTBEAT_MS 10
#define LONG_STRETCH_US 20000
#define ANSWER_LIMIT_US 500000      // no refresh drew by then: unanswered

typedef struct {
    lv_indev_t *indev;
    lv_indev_read_cb_t read;
    volatile int64_t touched_us;    // a finger came or moved, not yet read
    bool pressed;
    bool held;                      // the gate's own flag for this input
} probe_input_t;

static probe_input_t probes[2];
static display_input_gate_t gate;
static int64_t answer_from_us, answer_read_us;  // a press read, waiting for a refresh that draws
static bool answer_in_refresh;                  // the refresh running started after that read
static uint32_t screen_px;
static void (*on_frame)(int64_t start_us);
static int64_t beat_us;


static void stats_event_cb(lv_event_t *e) {
    const int64_t now = esp_timer_get_time();
    const lv_area_t *area = lv_event_get_param(e);

    switch (lv_event_get_code(e)) {
        case LV_EVENT_REFR_START:
            refresh_start_us = now;
            refresh_px = 0;
            answer_in_refresh = answer_from_us != 0 && now >= answer_read_us;
            if (answer_from_us != 0 && now - answer_from_us > ANSWER_LIMIT_US) {
                portENTER_CRITICAL(&acc_lock);
                acc.unanswered++;
                portEXIT_CRITICAL(&acc_lock);
                answer_from_us = 0;
                answer_in_refresh = false;
            }
            break;
        case LV_EVENT_RENDER_START:
            render_start_us = now;
            break;
        case LV_EVENT_RENDER_READY: {
            uint32_t us = (uint32_t) (now - render_start_us);
            portENTER_CRITICAL(&acc_lock);
            acc.renders++;
            acc.render_us_total += us;
            if (us > acc.render_us_max) acc.render_us_max = us;
            portEXIT_CRITICAL(&acc_lock);
            break;
        }
        case LV_EVENT_FLUSH_START:
            if (area != NULL) refresh_px += (uint32_t) lv_area_get_size(area);
            flush_call_start_us = now;
            break;
        case LV_EVENT_FLUSH_FINISH:
            portENTER_CRITICAL(&acc_lock);
            acc.flush_call_us += (uint64_t) (now - flush_call_start_us);
            acc.flush_calls++;
            portEXIT_CRITICAL(&acc_lock);
            break;
        case LV_EVENT_FLUSH_WAIT_START:
            flush_wait_start_us = now;
            break;
        case LV_EVENT_FLUSH_WAIT_FINISH:
            portENTER_CRITICAL(&acc_lock);
            acc.flush_wait_us += (uint64_t) (now - flush_wait_start_us);
            portEXIT_CRITICAL(&acc_lock);
            break;
        case LV_EVENT_REFR_READY: {
            if (refresh_px == 0) break;     // a refresh with nothing to redraw
            if (on_frame != NULL) {
                on_frame(refresh_start_us);
            }
            uint32_t us = (uint32_t) (now - refresh_start_us);
            const bool answered = answer_in_refresh;
            const uint32_t answer_us = (uint32_t) (now - answer_from_us);
            if (answered) {
                answer_from_us = 0;
                answer_in_refresh = false;
            }
            portENTER_CRITICAL(&acc_lock);
            if (answered) {
                acc.answers++;
                acc.answer_us_total += answer_us;
                if (answer_us > acc.answer_us_max) acc.answer_us_max = answer_us;
            }
            acc.refreshes++;
            acc.refresh_us_total += us;
            if (us > acc.refresh_us_max) acc.refresh_us_max = us;
            acc.flushed_px += refresh_px;
            if (refresh_px > acc.flushed_max_px) acc.flushed_max_px = refresh_px;
            if (refresh_px >= screen_px) acc.full_flushes++;
            portEXIT_CRITICAL(&acc_lock);
            break;
        }
        default:
            break;
    }
}


static void probe_read(lv_indev_t *indev, lv_indev_data_t *data) {
    probe_input_t *p = NULL;
    for (int i = 0; i < 2; i++) {
        if (probes[i].indev == indev) {
            p = &probes[i];
        }
    }
    if (p == NULL) {
        return;
    }
    p->read(indev, data);
    if (gate != NULL && gate(data->state == LV_INDEV_STATE_PRESSED, &p->held)) {
        data->state = LV_INDEV_STATE_RELEASED;
    }
    const int64_t touched = p->touched_us;
    if (touched == 0) {
        p->pressed = data->state == LV_INDEV_STATE_PRESSED;
        return;
    }
    p->touched_us = 0;
    const int64_t now = esp_timer_get_time();
    const uint32_t wait = (uint32_t) (now - touched);
    const bool pressed = data->state == LV_INDEV_STATE_PRESSED;
    if (pressed && !p->pressed) {
        answer_from_us = touched;
        answer_read_us = now;
    }
    p->pressed = pressed;
    portENTER_CRITICAL(&acc_lock);
    acc.touch_reads++;
    acc.touch_wait_us_total += wait;
    if (wait > acc.touch_wait_us_max) acc.touch_wait_us_max = wait;
    portEXIT_CRITICAL(&acc_lock);
}


void display_probe_indev(lv_indev_t *indev) {
    for (int i = 0; i < 2; i++) {
        if (probes[i].indev == NULL) {
            probes[i] = (probe_input_t) {.indev = indev, .read = indev->read_cb};
            lv_indev_set_read_cb(indev, probe_read);
            return;
        }
    }
}


void display_input_gate(display_input_gate_t g) {
    gate = g;
}


void IRAM_ATTR display_probe_touched(lv_indev_t *indev) {
    for (int i = 0; i < 2; i++) {
        if (probes[i].indev == indev && probes[i].touched_us == 0) {
            probes[i].touched_us = esp_timer_get_time();
        }
    }
}


static void heartbeat_cb(lv_timer_t *t) {
    (void) t;
    const int64_t now = esp_timer_get_time();
    if (beat_us != 0) {
        const int64_t late = now - beat_us - HEARTBEAT_MS * 1000;
        const uint32_t stretch = late > 0 ? (uint32_t) late : 0;
        portENTER_CRITICAL(&acc_lock);
        if (stretch > acc.stretch_us_max) acc.stretch_us_max = stretch;
        if (stretch > LONG_STRETCH_US) acc.long_stretches++;
        portEXIT_CRITICAL(&acc_lock);
    }
    beat_us = now;
}


void display_stats_take(display_stats_t *stats) {
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&acc_lock);
    stats_acc_t a = acc;
    acc = (stats_acc_t) {.window_start_us = now};
    portEXIT_CRITICAL(&acc_lock);

    *stats = (display_stats_t) {
        .window_ms = (uint32_t) ((now - a.window_start_us) / 1000),
        .refreshes = a.refreshes,
        .refresh_avg_us = a.refreshes ? (uint32_t) (a.refresh_us_total / a.refreshes) : 0,
        .refresh_max_us = a.refresh_us_max,
        .render_avg_us = a.renders ? (uint32_t) (a.render_us_total / a.renders) : 0,
        .render_max_us = a.render_us_max,
        .flushed_px = a.flushed_px,
        .flushed_max_px = a.flushed_max_px,
        .full_flushes = a.full_flushes,
        .touch_reads = a.touch_reads,
        .touch_wait_avg_us = a.touch_reads ? (uint32_t) (a.touch_wait_us_total / a.touch_reads) : 0,
        .touch_wait_max_us = a.touch_wait_us_max,
        .answers = a.answers,
        .answer_avg_us = a.answers ? (uint32_t) (a.answer_us_total / a.answers) : 0,
        .answer_max_us = a.answer_us_max,
        .unanswered = a.unanswered,
        .stretch_max_us = a.stretch_us_max,
        .long_stretches = a.long_stretches,
        .flush_calls = a.flush_calls,
        .flush_call_us = (uint32_t) a.flush_call_us,
        .flush_wait_us = (uint32_t) a.flush_wait_us,
    };
}


size_t display_stats_describe(char *out, size_t size) {
    display_stats_t s;
    display_stats_take(&s);
    const int n = snprintf(out, size,
             "\"window_ms\":%lu,\"refreshes\":%lu,\"refresh_avg_us\":%lu,\"refresh_max_us\":%lu,"
             "\"render_avg_us\":%lu,\"render_max_us\":%lu,\"flushed_px\":%llu,\"flushed_max_px\":%lu,"
             "\"full_flushes\":%lu,\"screen_px\":%lu,\"touch_reads\":%lu,\"touch_wait_avg_us\":%lu,"
             "\"touch_wait_max_us\":%lu,\"answers\":%lu,\"answer_avg_us\":%lu,\"answer_max_us\":%lu,\"unanswered\":%lu,"
             "\"stretch_max_us\":%lu,\"long_stretches\":%lu,\"flush_calls\":%lu,\"flush_call_us\":%lu,"
             "\"flush_wait_us\":%lu",
             (unsigned long) s.window_ms, (unsigned long) s.refreshes, (unsigned long) s.refresh_avg_us,
             (unsigned long) s.refresh_max_us, (unsigned long) s.render_avg_us, (unsigned long) s.render_max_us,
             (unsigned long long) s.flushed_px, (unsigned long) s.flushed_max_px, (unsigned long) s.full_flushes,
             (unsigned long) screen_px, (unsigned long) s.touch_reads, (unsigned long) s.touch_wait_avg_us,
             (unsigned long) s.touch_wait_max_us, (unsigned long) s.answers, (unsigned long) s.answer_avg_us,
             (unsigned long) s.answer_max_us, (unsigned long) s.unanswered, (unsigned long) s.stretch_max_us,
             (unsigned long) s.long_stretches, (unsigned long) s.flush_calls, (unsigned long) s.flush_call_us,
             (unsigned long) s.flush_wait_us);
    return n < 0 ? 0 : (size_t) n < size ? (size_t) n : size - 1;
}


void display_stats_start(lv_display_t *d, void (*frame)(int64_t start_us)) {
    on_frame = frame;
    screen_px = (uint32_t) (lv_display_get_horizontal_resolution(d) * lv_display_get_vertical_resolution(d));
    acc.window_start_us = esp_timer_get_time();
    lv_display_add_event_cb(d, stats_event_cb, LV_EVENT_ALL, NULL);
    lv_timer_create(heartbeat_cb, HEARTBEAT_MS, NULL);
}
