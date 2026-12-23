#include "screen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"

#define TAG "Screen"

#define QUEUE_LEN 32
#define RUN_EVERY_MS 10
#define FED_EVERY_MS 1000

// A sender waiting for its command: the argument comes back in it. Freed by whichever of the two lets go last (the
// sender may have stopped waiting)
typedef struct {
    SemaphoreHandle_t done;
    uint8_t arg[SCREEN_ARG_MAX];
    int refs;
} waiter_t;

typedef struct {
    screen_fn fn;
    uint8_t arg[SCREEN_ARG_MAX];
    waiter_t *waiter;
} command_t;

static void let_go(waiter_t *w) {
    if (__atomic_sub_fetch(&w->refs, 1, __ATOMIC_ACQ_REL) == 0) {
        vSemaphoreDelete(w->done);
        free(w);
    }
}

static QueueHandle_t queue;
static TaskHandle_t owner;


static void run_commands(lv_timer_t *timer) {
    (void) timer;
    command_t c;
    while (xQueueReceive(queue, &c, 0) == pdTRUE) {
        // A sender that stopped waiting took its command as not done: it is not done later, behind its back
        if (c.waiter != NULL && __atomic_load_n(&c.waiter->refs, __ATOMIC_ACQUIRE) == 1) {
            let_go(c.waiter);
            continue;
        }
        c.fn(c.arg);
        if (c.waiter != NULL) {
            memcpy(c.waiter->arg, c.arg, SCREEN_ARG_MAX);
            xSemaphoreGive(c.waiter->done);
            let_go(c.waiter);
        }
    }
}


void screen_run_waiting(void) {
    if (queue != NULL) {
        run_commands(NULL);
    }
}


void screen_start(void) {
    queue = xQueueCreate(QUEUE_LEN, sizeof(command_t));
    if (lvgl_port_lock(0)) {
        lv_timer_create(run_commands, RUN_EVERY_MS, NULL);
        lvgl_port_unlock();
    }
    owner = xTaskGetHandle("taskLVGL");     // esp_lvgl_port's task
}


static esp_task_wdt_user_handle_t watched;
static bool watching;

static void feed(lv_timer_t *t) {
    (void) t;
    if (watched != NULL) {
        esp_task_wdt_reset_user(watched);
    }
}

static void watch(void) {
    const esp_err_t err = esp_task_wdt_add_user("lvgl", &watched);
    if (err != ESP_OK) {
        watched = NULL;
        ESP_LOGE(TAG, "Its task is not watched: %s", esp_err_to_name(err));
    }
}

void screen_watch(void) {
    if (lvgl_port_lock(0)) {
        watch();
        lv_timer_create(feed, FED_EVERY_MS, NULL);
        watching = true;
        lvgl_port_unlock();
    }
}

void screen_watch_pause(bool pause) {
    if (!watching) {
        return;
    }
    if (pause && watched != NULL) {
        esp_task_wdt_delete_user(watched);
        watched = NULL;
    } else if (!pause && watched == NULL) {
        watch();
    }
}


static TaskHandle_t reader;    // the remote control while it reads the screen or stands in for its clock

bool screen_is_mine(void) {
    const TaskHandle_t me = xTaskGetCurrentTaskHandle();
    return owner != NULL && (me == owner || me == reader);
}


static bool send(screen_fn fn, const void *arg, size_t size, waiter_t *waiter) {
    if (queue == NULL || size > SCREEN_ARG_MAX) {
        return false;
    }
    command_t c = {.fn = fn, .waiter = waiter};
    if (size > 0) {
        memcpy(c.arg, arg, size);
    }
    if (xQueueSend(queue, &c, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Its queue is full: a command dropped");
        return false;
    }
    lvgl_port_task_wake(LVGL_PORT_EVENT_USER, NULL);
    return true;
}


bool screen_run(screen_fn fn, const void *arg, size_t size) {
    if (screen_is_mine()) {
        uint8_t copy[SCREEN_ARG_MAX];
        if (size > SCREEN_ARG_MAX) {
            return false;
        }
        memcpy(copy, arg, size);
        fn(copy);
        return true;
    }
    return send(fn, arg, size, NULL);
}


bool screen_run_wait(screen_fn fn, void *arg, size_t size, uint32_t timeout_ms) {
    if (screen_is_mine()) {
        if (size > SCREEN_ARG_MAX) {
            return false;
        }
        fn(arg);
        return true;
    }
    waiter_t *w = calloc(1, sizeof *w);
    if (w == NULL || (w->done = xSemaphoreCreateBinary()) == NULL) {
        free(w);
        return false;
    }
    w->refs = 2;
    if (!send(fn, arg, size, w)) {
        vSemaphoreDelete(w->done);
        free(w);
        return false;
    }
    const bool ok = xSemaphoreTake(w->done, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
    if (ok && size > 0) {
        memcpy(arg, w->arg, size);
    }
    let_go(w);
    return ok;
}


// ---- Who takes LVGL's lock: only the screen's own task should (ADR-010). The linker sends every call to
// lvgl_port_lock outside esp_lvgl_port here (-Wl,--wrap=lvgl_port_lock in main/CMakeLists.txt) ----

#define TAKERS 8
static char takers[TAKERS][configMAX_TASK_NAME_LEN];
static int taker_count;
static portMUX_TYPE takers_lock = portMUX_INITIALIZER_UNLOCKED;

void screen_read_lock(bool on) {
    reader = on ? xTaskGetCurrentTaskHandle() : NULL;
}

bool __real_lvgl_port_lock(uint32_t timeout_ms);

bool __wrap_lvgl_port_lock(uint32_t timeout_ms) {
    if (owner != NULL && !screen_is_mine()) {
        const char *name = pcTaskGetName(NULL);
        bool known = false;
        taskENTER_CRITICAL(&takers_lock);
        for (int i = 0; i < taker_count; i++) {
            known = known || strcmp(takers[i], name) == 0;
        }
        if (!known && taker_count < TAKERS) {
            snprintf(takers[taker_count++], sizeof takers[0], "%s", name);
        }
        taskEXIT_CRITICAL(&takers_lock);
        if (!known) {
            ESP_LOGW(TAG, "LVGL's lock taken by %s, not the screen's task", name);
        }
    }
    return __real_lvgl_port_lock(timeout_ms);
}


void screen_lock_takers(char *out, size_t size) {
    size_t at = snprintf(out, size, "[");
    taskENTER_CRITICAL(&takers_lock);
    for (int i = 0; i < taker_count && at < size; i++) {
        at += snprintf(out + at, size - at, "%s\"%s\"", i ? "," : "", takers[i]);
    }
    taskEXIT_CRITICAL(&takers_lock);
    if (at < size) {
        snprintf(out + at, size - at, "]");
    }
}
