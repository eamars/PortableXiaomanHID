#include "location.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "card.h"
#include "card_files.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "events.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "girl.h"
#include "hx.h"
#include "nvs.h"
#include "screen.h"
#include "settings.h"
#include "shared_cfg.h"
#include "web.h"

#define TAG "Location"

#define FOLDER HER_FOLDER "/locations"
#define NVS_SPACE "her"
#define NVS_PLACE "place"
#define FIRST "living_room"             // where she is until she goes somewhere
#define PLACES_MAX 24                   // as many as her go tool takes
#define WORDS_LEN 120
#define LOOK_EVERY_MS 20000
#define STACK 4096
#define PRIORITY 1

typedef enum { DAY, SUNSET, NIGHT, LIGHTS } light_t;
static const char *const LIGHT[LIGHTS] = {"day", "sunset", "night"};
static const char *const LIGHT_WORDS[LIGHTS] = {"by day", "at sunset", "at night"};

typedef struct {
    char name[FILE_NAME_LEN];
    char words[WORDS_LEN];              // what it is, from the end of its pictures' files
    bool has[LIGHTS];
    bool hers;                          // this girl's own: the others have another
} place_t;

HEAPS_CAPS_ATTR static place_t places[PLACES_MAX];
static int places_n;
HEAPS_CAPS_ATTR static char text[PLACES_MAX * (FILE_NAME_LEN + WORDS_LEN)];     // the same, for her go tool
static int at = -1;                     // the place she is in
static light_t light;                   // and the clock's light there
static lv_image_dsc_t picture[2];       // two, by turns: LVGL knows a new picture by its descriptor
static int now;
static void (*show_cb)(const lv_image_dsc_t *, bool);
static SemaphoreHandle_t shown;         // given once the picture before is drawn no more
static SemaphoreHandle_t moving;        // one change at a time: hers, or the clock's


// The light outside by the clock. With summer time the sun sets later; before the clock is set it is day
static light_t light_now(void) {
    static const int FROM[2][LIGHTS] = {{7 * 60, 17 * 60, 18 * 60 + 30}, {6 * 60 + 30, 19 * 60 + 30, 21 * 60}};
    const time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    if (tm.tm_year + 1900 < 2025) {
        return DAY;
    }
    const int m = tm.tm_hour * 60 + tm.tm_min;
    const int *from = FROM[tm.tm_isdst > 0];
    return m < from[DAY] || m >= from[NIGHT] ? NIGHT : m >= from[SUNSET] ? SUNSET : DAY;
}


// The light of the picture shown for `want`: a place without that one (no window) has another
static light_t light_there(const place_t *p, light_t want) {
    for (int i = 0; i < LIGHTS && !p->has[want]; i++) {
        want = (light_t) i;
    }
    return want;
}


static bool is_picture(const lv_image_header_t *h) {
    return h->magic == LV_IMAGE_HEADER_MAGIC && h->cf == LV_COLOR_FORMAT_RGB565 && h->stride == h->w * 2;
}


static bool read_words(const char *path, char *out, size_t size) {
    lv_image_header_t head;
    size_t n = 0;
    FILE *f = fopen(path, "rb");
    if (f != NULL && fread(&head, sizeof head, 1, f) == 1 && is_picture(&head) &&
        fseek(f, (long) (sizeof head + (size_t) head.stride * head.h), SEEK_SET) == 0) {
        n = fread(out, 1, size - 1, f);
    }
    out[n] = '\0';
    if (f != NULL) {
        fclose(f);
    }
    return n > 0;
}


// "living_room_night.bin" is living_room at night; "bedroom-claude_night.bin" the bedroom at night, for Claude-chan alone
static void add_file(const char *file) {
    const char *dot = strrchr(file, '.');
    if (dot == NULL || strcasecmp(dot, ".bin") != 0) {
        return;
    }
    char name[FILE_NAME_LEN], path[FILE_PATH_LEN];
    if (snprintf(name, sizeof name, "%.*s", (int) (dot - file), file) >= (int) sizeof name) {
        return;
    }
    snprintf(path, sizeof path, FOLDER "/%s.bin", name);
    char *last = strrchr(name, '_');
    int l = 0;
    while (last != NULL && l < LIGHTS && strcmp(last + 1, LIGHT[l]) != 0) {
        l++;
    }
    if (last == NULL || l == LIGHTS) {
        return;
    }
    *last = '\0';
    char *whose = strchr(name, '-');
    if (whose != NULL) {
        *whose++ = '\0';
        if (strcmp(whose, girl_name()) != 0) {
            return;
        }
    }
    int i = 0;
    while (i < places_n && strcmp(places[i].name, name) != 0) {
        i++;
    }
    if (i == PLACES_MAX) {
        return;
    }
    if (i == places_n) {
        place_t *p = &places[i];
        *p = (place_t) {0};
        if (!read_words(path, p->words, sizeof p->words)) {
            ESP_LOGE(TAG, "%s is not a location (tools/face_bake/make_location.py)", path);
            return;
        }
        strcpy(p->name, name);
        p->hers = whose != NULL;
        places_n++;
    }
    places[i].has[l] = true;
}


static int by_name(const void *a, const void *b) {
    return strcmp(((const place_t *) a)->name, ((const place_t *) b)->name);
}

static int find(const char *name) {
    for (int i = 0; i < places_n; i++) {
        if (strcmp(places[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}


static bool read_picture(int place, light_t want, lv_image_dsc_t *out) {
    char path[FILE_PATH_LEN];
    size_t size;
    snprintf(path, sizeof path, FOLDER "/%s%s%s_%s.bin", places[place].name, places[place].hers ? "-" : "",
             places[place].hers ? girl_name() : "", LIGHT[light_there(&places[place], want)]);
    uint8_t *data = card_read_once(path, &size);
    lv_image_header_t head = {0};
    if (data != NULL && size >= sizeof head) {
        memcpy(&head, data, sizeof head);
    }
    if (data == NULL || !is_picture(&head) || size < sizeof head + (size_t) head.stride * head.h) {
        ESP_LOGE(TAG, "%s could not be read", path);
        heap_caps_free(data);
        return false;
    }
    *out = (lv_image_dsc_t) {.header = head, .data_size = (uint32_t) head.stride * head.h, .data = data + sizeof head};
    return true;
}

static void let_go(lv_image_dsc_t *p) {
    if (p->data != NULL) {
        heap_caps_free((uint8_t *) p->data - sizeof(lv_image_header_t));
        p->data = NULL;
    }
}


typedef struct {
    int picture;
    bool slowly;
} show_t;

static void show(void *arg) {
    const show_t *s = arg;
    now = s->picture;
    show_cb(&picture[now], s->slowly);
}

void location_shown(void) {
    xSemaphoreGive(shown);
}

// Her in that place, in that light. `moving` is held
static bool change(int place, light_t to) {
    if (place != at || light_there(&places[place], to) != light_there(&places[at], light)) {
        const show_t s = {.picture = !now, .slowly = place == at};
        if (!read_picture(place, to, &picture[s.picture])) {
            return false;
        }
        if (!screen_run(show, &s, sizeof s)) {
            let_go(&picture[s.picture]);
            return false;
        }
        xSemaphoreTake(shown, portMAX_DELAY);       // the screen's task gives it, or its watchdog restarts the Tab5
        let_go(&picture[!s.picture]);
    }
    at = place;
    light = to;
    return true;
}


bool location_go(const char *place, char *err, size_t err_size) {
    const int to = find(place);
    if (to < 0 || moving == NULL) {
        snprintf(err, err_size, "there is no such place (GET /locations lists them)");
        return false;
    }
    xSemaphoreTake(moving, portMAX_DELAY);
    const bool moved = to != at, ok = change(to, light_now());
    xSemaphoreGive(moving);
    if (!ok) {
        snprintf(err, err_size, "its picture could not be shown");
        return false;
    }
    if (moved) {
        const char *by = settings_changed_by();
        if (strcmp(by, "you") == 0) {
            events_add_quiet("you went to %s", places[to].words);
        } else {
            events_add("%s took you to %s", by, places[to].words);
        }
        nvs_handle_t h;
        if (nvs_open(NVS_SPACE, NVS_READWRITE, &h) == ESP_OK) {
            nvs_set_str(h, NVS_PLACE, places[to].name);
            nvs_commit(h);
            nvs_close(h);
        }
        ESP_LOGI(TAG, "She is in %s", places[to].name);
    }
    return true;
}


static void follow_the_clock(void *arg) {
    (void) arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(LOOK_EVERY_MS));
        xSemaphoreTake(moving, portMAX_DELAY);
        const light_t to = light_now();
        if (to != light && !change(at, to)) {
            light = to;                 // not tried again until the next one
        }
        xSemaphoreGive(moving);
    }
}

void location_start(void) {
    if (at >= 0 && show_cb != NULL) {
        moving = xSemaphoreCreateMutex();
        shown = xSemaphoreCreateBinary();
        xTaskCreate(follow_the_clock, "location", STACK, NULL, PRIORITY, NULL);
    }
}


void location_load(void) {
    DIR *d = opendir(FOLDER);
    for (struct dirent *e = d ? readdir(d) : NULL; e != NULL; e = readdir(d)) {
        add_file(e->d_name);
    }
    if (d != NULL) {
        closedir(d);
    }
    if (places_n == 0) {
        ESP_LOGW(TAG, "No locations on the card (tools/remote/xh.py locations): she stands before black");
        return;
    }
    qsort(places, (size_t) places_n, sizeof places[0], by_name);
    size_t n = 0;
    for (int i = 0; i < places_n; i++) {
        n += (size_t) snprintf(text + n, sizeof text - n, "%s\t%s\n", places[i].name, places[i].words);
    }
    char name[FILE_NAME_LEN] = "";
    size_t len = sizeof name;
    nvs_handle_t h;
    if (nvs_open(NVS_SPACE, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_str(h, NVS_PLACE, name, &len);
        nvs_close(h);
    }
    int place = find(name);
    place = place < 0 ? find(FIRST) : place;
    place = place < 0 ? 0 : place;
    light = light_now();
    if (read_picture(place, light, &picture[now])) {
        at = place;
        ESP_LOGI(TAG, "%d locations; she is in %s", places_n, places[at].name);
    }
}


const lv_image_dsc_t *location_picture(void) {
    return at >= 0 ? &picture[now] : NULL;
}

void location_on_change(void (*fn)(const lv_image_dsc_t *, bool)) {
    show_cb = fn;
}

const char *location_places(void) {
    return at >= 0 ? text : NULL;
}

void location_words(char *out, size_t size) {
    snprintf(out, size, "You are in %s, %s.", places[at].words, LIGHT_WORDS[light]);
}

void location_status(char *out, size_t size) {
    snprintf(out, size, "\"location\":\"%s\",\"light\":\"%s\"", at >= 0 ? places[at].name : "", LIGHT[light]);
}


// ---- Over the network --------------------------------------------------------------------------------------------

esp_err_t locations_get(httpd_req_t *req) {
    buf_t b = {0};
    char s[80];
    location_status(s, sizeof s);
    buf_printf(&b, "{%s,\"places\":[", s);
    for (int i = 0; i < places_n; i++) {
        buf_printf(&b, "%s{\"name\":\"%s\",\"what\":", i ? "," : "", places[i].name);
        buf_json_str(&b, places[i].words, strlen(places[i].words));
        buf_puts(&b, ",\"lights\":[");
        for (int l = 0, n = 0; l < LIGHTS; l++) {
            if (places[i].has[l]) {
                buf_printf(&b, "%s\"%s\"", n++ ? "," : "", LIGHT[l]);
            }
        }
        buf_puts(&b, "]}");
    }
    buf_puts(&b, "]}");
    const esp_err_t r = b.oom ? httpd_resp_send_500(req) : web_reply_json(req, b.p);
    buf_free(&b);
    return r;
}


esp_err_t location_go_post(httpd_req_t *req) {
    char to[FILE_NAME_LEN], err[96];
    if (!settings_web_hers(req)) {
        return ESP_OK;
    }
    web_seen("the remote control took her somewhere");
    if (!web_query(req, "to", to, sizeof to)) {
        return web_reply(req, "400 Bad Request", "text/plain", "go?to=<place> (GET /locations)\n");
    }
    return settings_hers("location", to, "the remote control", err, sizeof err) ?
           web_reply(req, "200 OK", "text/plain", "ok\n") : web_reply(req, "400 Bad Request", "text/plain", err);
}


esp_err_t location_post(httpd_req_t *req) {
    char path[FILE_PATH_LEN], name[FILE_NAME_LEN], words[WORDS_LEN];
    if (!web_query(req, "name", name, sizeof name) || !file_name_ok(name)) {
        return web_reply(req, "400 Bad Request", "text/plain", "location?name=<place>_<day, sunset or night>\n");
    }
    if (file_receive(req, FOLDER, path, sizeof path) != ESP_OK) {
        return ESP_OK;
    }
    if (!read_words(path, words, sizeof words)) {
        remove(path);
        return web_reply(req, "400 Bad Request", "text/plain", "not a location (tools/face_bake/board/tab5/locations/)\n");
    }
    if (file_place(path, FOLDER, name) != ESP_OK) {
        return web_reply(req, "500 Internal Server Error", "text/plain", "not written to the card\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok, there from the next restart\n");
}
