#include "her.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_vfs_fat.h"
#include "esp_netif_types.h"
#include "face_view.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hx.h"
#include "wifi.h"

#define TAG "Her"

#define SETTINGS HER_ROOT "/settings.json"
#define DATA HER_ROOT "/data"
#define CHAT_BYTES (48 * 1024)
#define INBOX 4
#define TASK_STACK (32 * 1024)
#define LOOK_HOLD_MS 4000

static agent_t ag;
static bool ready;            // her harness is open
static volatile bool busy;
static QueueHandle_t inbox;
static SemaphoreHandle_t chat_lock;
static char *chat;            // the chat as text, a ring of CHAT_BYTES
static size_t chat_start, chat_end;   // positions of the oldest kept byte and the next one
static int mode;              // 0 between lines, 1 her thinking, 2 her words
static char *words;           // her words in this turn, for the bubble
static size_t words_n, words_cap;

// ------------------------------------------------------------ the chat, as text
static void chat_put(const char *s, size_t n) {
    xSemaphoreTake(chat_lock, portMAX_DELAY);
    for (size_t i = 0; i < n; i++) {
        chat[chat_end % CHAT_BYTES] = s[i];
        chat_end++;
    }
    if (chat_end - chat_start > CHAT_BYTES) {
        chat_start = chat_end - CHAT_BYTES;
    }
    xSemaphoreGive(chat_lock);
}

static void chat_puts(const char *s) {
    chat_put(s, strlen(s));
}

static void chat_line(const char *fmt, ...) {
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (mode) {
        chat_puts("\n");
    }
    mode = 0;
    chat_puts(line);
    chat_puts("\n");
}

size_t her_chat_read(size_t from, char *buf, size_t size, size_t *next) {
    xSemaphoreTake(chat_lock, portMAX_DELAY);
    if (from < chat_start || from > chat_end) {
        from = chat_start;
    }
    size_t n = chat_end - from < size ? chat_end - from : size;
    // not inside a character: the reader decodes each part on its own
    while (n > 0 && from + n < chat_end && (chat[(from + n) % CHAT_BYTES] & 0xC0) == 0x80) {
        n--;
    }
    for (size_t i = 0; i < n; i++) {
        buf[i] = chat[(from + i) % CHAT_BYTES];
    }
    *next = from + n;
    xSemaphoreGive(chat_lock);
    return n;
}

bool her_busy(void) {
    return busy;
}

// ------------------------------------------------------------ what the harness shows
static void ui_text(const char *s, size_t n) {
    if (mode != 2) {
        chat_puts(mode ? "\n" : "");
        chat_puts(ag.set.name);
        chat_puts(": ");
    }
    mode = 2;
    chat_put(s, n);
    if (words_n + n + 1 > words_cap) {
        size_t cap = (words_n + n + 1) * 2;
        char *w = heap_caps_realloc(words, cap, MALLOC_CAP_SPIRAM);
        if (w == NULL) {
            return;
        }
        words = w;
        words_cap = cap;
    }
    memcpy(words + words_n, s, n);
    words_n += n;
    words[words_n] = '\0';
}

static bool thinking_line;   // the next character of her thinking starts a line of the chat

// Every line of her thinking is marked, so the page never shows it as her words
static void ui_thinking(const char *s, size_t n) {
    if (mode != 1) {
        if (mode == 0) {
            face_view_express("thinking");
        }
        chat_puts(mode ? "\n" : "");
        thinking_line = true;
    }
    mode = 1;
    while (n) {
        if (thinking_line) {
            chat_puts("(thinking) ");
            thinking_line = false;
        }
        const char *nl = memchr(s, '\n', n);
        const size_t k = nl ? (size_t) (nl - s) + 1 : n;
        chat_put(s, k);
        thinking_line = nl != NULL;
        s += k;
        n -= k;
    }
}

static void ui_face(const char *expression, const char *look) {
    face_view_express(expression);
    face_view_look(look, LOOK_HOLD_MS);
    chat_line("[face: %s, looking %s]", expression, look);
}

static void ui_tool(const char *name, const char *input) {
    chat_line("[%s %.200s%s]", name, input, strlen(input) > 200 ? "..." : "");
}

static void ui_note(const char *line) {
    ESP_LOGI(TAG, "%s", line);
    chat_line("[harness] %s", line);
}

static long field(const char *json, const char *key) {
    char k[40];
    snprintf(k, sizeof(k), "\"%s\":", key);
    const char *p = strstr(json, k);
    return p ? atol(p + strlen(k)) : 0;
}

static void ui_stats(const char *json) {
    ESP_LOGI(TAG, "Request %s", json);
    const long in = field(json, "input"), cw = field(json, "cache_write"), cr = field(json, "cache_read");
    const long total = in + cw + cr;
    chat_line("[%ld tokens, %ld%% from the cache, first token %.1f s, all %.1f s, request %ld KB, harness CPU %ld ms, "
              "memory peak %ld KB]",
              total, total ? cr * 100 / total : 0, field(json, "ttft_ms") / 1000.0, field(json, "total_ms") / 1000.0,
              field(json, "req_bytes") / 1024, field(json, "cpu_ms"), field(json, "mem_peak") / 1024);
}

// ------------------------------------------------------------ her task
// The time zone is in her settings ("tz", POSIX form), so wall-clock times she reads are local
static void set_time_zone(void) {
    FILE *f = fopen(SETTINGS, "rb");
    if (f == NULL) {
        return;
    }
    char text[2048];
    const size_t n = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    jarena_t a = {0};
    const jv_t *s = json_parse(&a, text, n);
    const char *tz = jstr(jget(s, "tz"), NULL);
    if (tz != NULL) {
        setenv("TZ", tz, 1);
        tzset();
    }
    jarena_free(&a);
}

static void open_her(void) {
    if (ready) {
        agent_close(&ag);
        ready = false;
    }
    set_time_zone();
    const hx_ui_t ui = {ui_text, ui_thinking, ui_face, ui_tool, ui_note, ui_stats};
    char err[300];
    ready = agent_open(&ag, SETTINGS, DATA, ui, err, sizeof(err));
    if (!ready) {
        ESP_LOGW(TAG, "Not started: %s", err);
        chat_line("[harness] Not started: %s. Upload her settings from the computer: "
                  "venv\\Scripts\\python.exe tools/remote/xh.py harness-setup", err);
        return;
    }
    face_view_express(ag.face);
}

static void turn(const char *text) {
    words_n = 0;
    if (words) {
        words[0] = '\0';
    }
    mode = 0;
    agent_turn(&ag, text);
    if (mode) {
        chat_puts("\n");
        mode = 0;
    }
    if (words_n) {
        face_view_say(words);
    }
    face_view_express(ag.face);   // her own expression again, after "thinking"
}

static void her_task(void *arg) {
    (void) arg;
    open_her();
    // A quiet compaction due at start needs the engine: give Wi-Fi a moment to connect first
    for (int i = 0; i < 300 && !wifi_connected(); i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    for (;;) {
        const int left = ready ? agent_quiet_left_s(&ag) : -1;
        char *msg = NULL;
        if (xQueueReceive(inbox, &msg, left < 0 ? portMAX_DELAY : pdMS_TO_TICKS(left * 1000 + 50)) != pdTRUE) {
            busy = true;
            agent_idle(&ag);
            busy = false;
            continue;
        }
        busy = true;
        chat_line("\nyou> %s", msg);
        if (!strcmp(msg, "/reload")) {
            open_her();
            if (ready) {
                chat_line("[harness] Reloaded her settings and character");
            }
        } else if (!ready) {
            open_her();   // settings may have arrived since
            if (ready && msg[0] != '/') {
                turn(msg);
            }
        } else if (!strcmp(msg, "/compact")) {
            agent_compact(&ag, "asked");
        } else if (!strcmp(msg, "/status")) {
            chat_line("[harness] conversation %d, %ld tokens, quiet compaction in %d s; memory %u KB now, %u KB peak, "
                      "cap %u KB; storage %u of %u KB", ag.conv, ag.tokens, agent_quiet_left_s(&ag),
                      (unsigned) (hx_mem.now / 1024), (unsigned) (hx_mem.peak / 1024), (unsigned) (hx_mem.cap / 1024),
                      (unsigned) (hx_store.used / 1024), (unsigned) (hx_store.cap / 1024));
        } else if (msg[0] == '/') {
            chat_line("[harness] commands: /compact, /status, /reload");
        } else {
            turn(msg);
        }
        free(msg);
        busy = false;
    }
}

static void clock_set(struct timeval *tv) {
    char when[64];
    plat_local_time(tv->tv_sec, when, sizeof(when));
    ESP_LOGI(TAG, "Clock set: %s", when);
}


bool her_send(const char *text) {
    if (inbox == NULL) {
        return false;
    }
    char *copy = strdup(text);
    if (copy == NULL) {
        return false;
    }
    if (xQueueSend(inbox, &copy, 0) != pdTRUE) {
        free(copy);
        return false;
    }
    return true;
}

void her_start(void) {
    chat = heap_caps_malloc(CHAT_BYTES, MALLOC_CAP_SPIRAM);
    chat_lock = xSemaphoreCreateMutex();
    inbox = xQueueCreate(INBOX, sizeof(char *));
    if (chat == NULL || chat_lock == NULL || inbox == NULL) {
        ESP_LOGE(TAG, "No memory to start");
        inbox = NULL;
        return;
    }

    // The wall clock, for the times she is told. NTP starts again each time the unit gets its address: started
    // before that, its first try fails and it may not try again for long
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    sntp.renew_servers_after_new_IP = true;
    sntp.ip_event_to_renew = IP_EVENT_STA_GOT_IP;
    sntp.sync_cb = clock_set;
    if (esp_netif_sntp_init(&sntp) != ESP_OK) {
        ESP_LOGW(TAG, "NTP didn't start: she won't know the time");
    }

    const esp_vfs_fat_mount_config_t mount = {
        .max_files = 6,
        .format_if_mount_failed = true,
        .allocation_unit_size = 4096,
    };
    wl_handle_t wl;
    const esp_err_t ret = esp_vfs_fat_spiflash_mount_rw_wl(HER_ROOT, "harness", &mount, &wl);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Her storage: %s (is the partition table with `harness` flashed?)", esp_err_to_name(ret));
        chat_line("[harness] Her storage can't be mounted: %s", esp_err_to_name(ret));
        inbox = NULL;
        return;
    }
    // Her stack is in internal RAM: tasks that write to flash can't have theirs in PSRAM
    if (xTaskCreatePinnedToCore(her_task, "her", TASK_STACK, NULL, 3, NULL, 0) != pdPASS) {
        ESP_LOGE(TAG, "Can't start her task");
        inbox = NULL;
    }
}
