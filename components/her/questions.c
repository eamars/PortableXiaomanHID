#include "questions.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "shared_cfg.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "events.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "esp_heap_caps.h"
#include "hx.h"

#define TAG "Questions"
#define TASK_STACK 3072
#define SECONDS_DEFAULT 60
#define SECONDS_MIN 10
#define SECONDS_MAX 600

static question_t open_q[QUESTIONS_MAX];    // in the order asked
static int open_n;
static uint32_t next_id = 1;
static volatile uint32_t version;
static SemaphoreHandle_t lock;
static TaskHandle_t task;


// Removes the open question at i, keeping the order; under the lock
static void drop(int i) {
    memmove(&open_q[i], &open_q[i + 1], (size_t) (open_n - i - 1) * sizeof open_q[0]);
    open_n--;
    version++;
}


// Ends the questions whose time is up, and sleeps until the next one's
static void questions_task(void *arg) {
    (void) arg;
    for (;;) {
        TickType_t wait = portMAX_DELAY;
        question_t ended = {0};
        bool any = false;
        xSemaphoreTake(lock, portMAX_DELAY);
        const int64_t now = esp_timer_get_time();
        for (int i = 0; i < open_n; i++) {
            if (open_q[i].deadline_us <= now) {
                ended = open_q[i];
                drop(i);
                any = true;
                break;
            }
            const TickType_t t = pdMS_TO_TICKS((open_q[i].deadline_us - now) / 1000 + 1);
            wait = t < wait ? t : wait;
        }
        xSemaphoreGive(lock);
        if (any && ended.decided) {
            ended.decided(-1);
            continue;
        }
        if (any) {
            events_add("no answer to your question \"%s\" in %d s%s%s%s", ended.text, ended.seconds,
                       ended.preferred >= 0 ? ": your own choice stands, " : "",
                       ended.preferred >= 0 ? ended.answers[ended.preferred] : "",
                       ended.seen ? "" : " (the menu or your settings were on the screen the whole time)");
            continue;
        }
        ulTaskNotifyTake(pdTRUE, wait);
    }
}


static bool (*fit_check)(const question_t *q, char *err, size_t err_size);
static SemaphoreHandle_t trial_lock;     // the question tried by fit_check; not `lock`, which the card takes under LVGL's

void questions_set_fit_check(bool (*fits)(const question_t *q, char *err, size_t err_size)) {
    fit_check = fits;
}


void questions_start(void) {
    lock = xSemaphoreCreateMutex();
    trial_lock = xSemaphoreCreateMutex();
    // Its stack in PSRAM: it never writes to flash, and internal RAM is kept for the tasks that do
    if (lock == NULL || xTaskCreatePinnedToCoreWithCaps(questions_task, "questions", TASK_STACK, NULL, PRIO_BACKGROUND,
                                                        &task, tskNO_AFFINITY, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "Not started: she can't ask questions");
        lock = NULL;
    }
}


static uint32_t ask(const char *text, const char *const *answers, int n, const char *preferred, int seconds,
                    void (*decided)(int answer), char *err, size_t err_size) {
    if (lock == NULL) {
        snprintf(err, err_size, "questions are not running on this device");
        return 0;
    }
    if (text == NULL || !*text || strlen(text) >= QUESTION_TEXT) {
        snprintf(err, err_size, "a question is 1 to %d bytes", QUESTION_TEXT - 1);
        return 0;
    }
    if (n < 0 || n > QUESTION_ANSWERS) {
        snprintf(err, err_size, "up to %d answers to choose from, or none for a typed answer", QUESTION_ANSWERS);
        return 0;
    }
    for (int i = 0; i < n; i++) {
        if (answers[i] == NULL || !*answers[i] || strlen(answers[i]) >= QUESTION_ANSWER) {
            snprintf(err, err_size, "an answer is 1 to %d bytes", QUESTION_ANSWER - 1);
            return 0;
        }
    }
    int choice = -1;
    for (int i = 0; i < n && preferred != NULL; i++) {
        if (strcasecmp(preferred, answers[i]) == 0) {
            choice = i;
        }
    }
    if (n > 0 && choice < 0 && !decided) {
        snprintf(err, err_size, "default: one of its answers, the one she would pick (it stands if nobody answers)");
        return 0;
    }
    if (fit_check != NULL && trial_lock != NULL) {
        static question_t trial;     // her task's and the web server's stacks are small; asks are rare
        xSemaphoreTake(trial_lock, portMAX_DELAY);
        memset(&trial, 0, sizeof trial);
        snprintf(trial.text, sizeof trial.text, "%s", text);
        for (int i = 0; i < n; i++) {
            snprintf(trial.answers[i], sizeof trial.answers[i], "%s", answers[i]);
        }
        trial.n = n;
        trial.preferred = choice;
        const bool fits = fit_check(&trial, err, err_size);
        xSemaphoreGive(trial_lock);
        if (!fits) {
            return 0;
        }
    }
    seconds = seconds == 0 ? SECONDS_DEFAULT : seconds < SECONDS_MIN ? SECONDS_MIN
              : seconds > SECONDS_MAX ? SECONDS_MAX : seconds;
    uint32_t id = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    if (open_n < QUESTIONS_MAX) {
        question_t *q = &open_q[open_n++];
        memset(q, 0, sizeof *q);
        q->id = id = next_id++;
        snprintf(q->text, sizeof q->text, "%s", text);
        for (int i = 0; i < n; i++) {
            snprintf(q->answers[i], sizeof q->answers[i], "%s", answers[i]);
        }
        q->n = n;
        q->preferred = choice;
        q->seconds = seconds;
        q->decided = decided;
        q->deadline_us = esp_timer_get_time() + (int64_t) seconds * 1000000;
        version++;
    }
    xSemaphoreGive(lock);
    if (id == 0) {
        snprintf(err, err_size, "%d questions are open already: wait for one to be answered or to end", QUESTIONS_MAX);
        return 0;
    }
    xTaskNotifyGive(task);
    ESP_LOGI(TAG, "Asked %lu: %s (%d answers, %d s)", (unsigned long) id, text, n, seconds);
    return id;
}


uint32_t questions_ask(const char *text, const char *const *answers, int n, const char *preferred, int seconds,
                       char *err, size_t err_size) {
    return ask(text, answers, n, preferred, seconds, NULL, err, err_size);
}


uint32_t questions_ask_here(const char *text, const char *const *answers, int n, int seconds, void (*decided)(int answer),
                            char *err, size_t err_size) {
    return ask(text, answers, n, NULL, seconds, decided, err, err_size);
}


const char QUESTIONS_HERE[] = "on the screen";

bool questions_answer(uint32_t id, const char *answer, const char *where, char *err, size_t err_size) {
    if (lock == NULL) {
        snprintf(err, err_size, "questions are not running on this device");
        return false;
    }
    question_t q = {0};
    bool found = false, fits = false, elsewhere = false;
    int at = -1;
    xSemaphoreTake(lock, portMAX_DELAY);
    for (int i = 0; i < open_n && !found; i++) {
        if (open_q[i].id != id) {
            continue;
        }
        found = true;
        q = open_q[i];
        elsewhere = q.decided && where != QUESTIONS_HERE;
        if (elsewhere) {
            continue;
        }
        fits = q.n == 0 ? answer != NULL && *answer : false;
        for (int k = 0; k < q.n && answer != NULL; k++) {
            if (strcasecmp(answer, q.answers[k]) == 0) {
                answer = q.answers[k];
                at = k;
                fits = true;
            }
        }
        if (fits) {
            drop(i);
        }
    }
    xSemaphoreGive(lock);
    if (!found) {
        snprintf(err, err_size, "question %lu is not open (answered already, or its time ran out)", (unsigned long) id);
        return false;
    }
    if (elsewhere) {
        snprintf(err, err_size, "this one is answered on the device's own screen only");
        return false;
    }
    if (!fits) {
        snprintf(err, err_size, q.n ? "not one of its answers" : "an empty answer");
        return false;
    }
    xTaskNotifyGive(task);
    if (q.decided) {
        q.decided(at);
        return true;
    }
    events_add("someone answered your question \"%s\" %s: %.*s", q.text, where, QUESTION_TEXT, answer);
    return true;
}


bool questions_first(question_t *out) {
    if (lock == NULL) {
        return false;
    }
    xSemaphoreTake(lock, portMAX_DELAY);
    const bool any = open_n > 0;
    if (any) {
        *out = open_q[0];
    }
    xSemaphoreGive(lock);
    return any;
}


void questions_seen(uint32_t id) {
    xSemaphoreTake(lock, portMAX_DELAY);
    for (int i = 0; i < open_n; i++) {
        if (open_q[i].id == id) {
            open_q[i].seen = true;
        }
    }
    xSemaphoreGive(lock);
}


uint32_t questions_version(void) {
    return version;
}


size_t questions_json(char *out, size_t size) {
    question_t qs[QUESTIONS_MAX];
    int n = 0;
    if (lock != NULL) {
        xSemaphoreTake(lock, portMAX_DELAY);
        n = open_n;
        memcpy(qs, open_q, (size_t) n * sizeof qs[0]);
        xSemaphoreGive(lock);
    }
    const int64_t now = esp_timer_get_time();
    buf_t b = {0};
    buf_puts(&b, "[");
    for (int i = 0; i < n; i++) {
        if (qs[i].decided) {
            continue;
        }
        buf_printf(&b, "%s{\"id\":%lu,\"question\":", b.n > 1 ? "," : "", (unsigned long) qs[i].id);
        buf_json_str(&b, qs[i].text, strlen(qs[i].text));
        buf_puts(&b, ",\"answers\":[");
        for (int k = 0; k < qs[i].n; k++) {
            if (k) buf_puts(&b, ",");
            buf_json_str(&b, qs[i].answers[k], strlen(qs[i].answers[k]));
        }
        buf_puts(&b, "],\"default\":");
        if (qs[i].preferred >= 0) {
            buf_json_str(&b, qs[i].answers[qs[i].preferred], strlen(qs[i].answers[qs[i].preferred]));
        } else {
            buf_puts(&b, "null");
        }
        const int64_t left = (qs[i].deadline_us - now) / 1000000;
        buf_printf(&b, ",\"seconds\":%d,\"seconds_left\":%d}", qs[i].seconds, (int) (left > 0 ? left : 0));
    }
    buf_puts(&b, "]\n");
    size_t len = 0;
    if (!b.oom && b.n < size) {
        memcpy(out, b.p, b.n + 1);
        len = b.n;
    } else if (size > 3) {
        len = (size_t) snprintf(out, size, "[]\n");
    }
    buf_free(&b);
    return len;
}
