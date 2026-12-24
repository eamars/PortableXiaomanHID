#include "web.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "crash_report.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "firmware.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "log_ring.h"
#include "screen.h"
#include "screen_shot.h"
#include "shared_cfg.h"
#include "wifi.h"

#define TAG "RemoteHTTP"

static const web_device_t *device;

// How far the last upload got, kept across a reset (RTC memory survives everything but a power cut), so an upload
// that ended in a reset says where
#define UPLOAD_MAGIC 0x55504c44u   // "UPLD"
RTC_NOINIT_ATTR static uint32_t upload_magic, upload_bytes, upload_total;


esp_err_t web_reply(httpd_req_t *req, const char *status, const char *type, const char *body) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, type);
    return httpd_resp_sendstr(req, body);
}


esp_err_t web_reply_json(httpd_req_t *req, const char *json) {
    return web_reply(req, "200 OK", "application/json", json);
}


// A value of the request's query string. The string whole: a longer one than this finds nothing
#define QUERY_MAX 384

bool web_query(httpd_req_t *req, const char *key, char *value, size_t size) {
    char q[QUERY_MAX];
    return httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
           httpd_query_key_value(q, key, value, size) == ESP_OK;
}


bool web_text_body(httpd_req_t *req, char *buf, size_t size) {
    if (req->content_len >= size) {
        return false;
    }
    size_t got = 0;
    while (got < req->content_len) {
        const int n = httpd_req_recv(req, buf + got, req->content_len - got);
        if (n <= 0) {
            return false;
        }
        got += (size_t) n;
    }
    buf[got] = '\0';
    return true;
}

bool web_small_body(httpd_req_t *req, char *buf, size_t size) {
    return req->content_len > 0 && web_text_body(req, buf, size);
}

char *web_message_body(httpd_req_t *req, size_t max, const char *wanted) {
    char *text = malloc(max + 1);
    if (text == NULL) {
        httpd_resp_send_500(req);
    } else if (!web_small_body(req, text, max + 1)) {
        free(text);
        text = NULL;
        web_reply(req, "400 Bad Request", "text/plain", wanted);
    }
    return text;
}


esp_err_t web_receive(httpd_req_t *req, web_sink_t write, void *ctx) {
    char *buf = malloc(WEB_CHUNK);
    if (buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    size_t left = req->content_len;
    esp_err_t ret = ESP_OK;
    int waits = 0;
    while (left > 0 && ret == ESP_OK) {
        int n = httpd_req_recv(req, buf, left < WEB_CHUNK ? left : WEB_CHUNK);
        // A sender gone without closing would hold the server here for good: three waits with nothing is the end
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++waits < 3) {
            continue;
        }
        waits = 0;
        if (n <= 0) {
            ret = ESP_FAIL;
            break;
        }
        ret = write(ctx, buf, n);
        left -= n;
    }
    free(buf);
    return ret;
}



esp_err_t web_lines_get(httpd_req_t *req, web_lines_t read, size_t size, const char *type, const char *next_hdr) {
    char value[16];
    const uint32_t from = web_query(req, "from", value, sizeof(value)) ? strtoul(value, NULL, 10) : 0;
    char *buf = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    uint32_t next;
    const size_t n = read(from, buf, size, &next);
    char at[16];
    snprintf(at, sizeof(at), "%lu", (unsigned long) next);
    httpd_resp_set_type(req, type);
    httpd_resp_set_hdr(req, next_hdr, at);
    const esp_err_t ret = httpd_resp_send(req, buf, n);
    free(buf);
    return ret;
}

#define PARTS_MAX 4
static const char *part_help[PARTS_MAX];    // what each part added says of its own requests
static size_t part_count;

static esp_err_t help_get(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    esp_err_t ret = httpd_resp_sendstr_chunk(req, device->help);
    for (size_t i = 0; i < part_count && ret == ESP_OK; i++) {
        ret = httpd_resp_sendstr_chunk(req, part_help[i]);
    }
    return ret == ESP_OK ? httpd_resp_sendstr_chunk(req, NULL) : ret;
}


#define STATUS_SIZE 3072
#define STATUS_OWN 1536

static esp_err_t status_get(httpd_req_t *req) {
    EXT_RAM_BSS_ATTR static char own[STATUS_OWN];    // the HTTP server's task only
    char *buf = malloc(STATUS_SIZE);
    char net[128], elf[17], upload[64] = "null", fw[160], takers[160];
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    if (upload_magic == UPLOAD_MAGIC) {
        snprintf(upload, sizeof(upload), "{\"bytes\":%lu,\"of\":%lu}", (unsigned long) upload_bytes,
                 (unsigned long) upload_total);
    }
    esp_app_get_elf_sha256(elf, sizeof(elf));
    wifi_status(net, sizeof(net));
    firmware_status(fw, sizeof(fw));
    screen_lock_takers(takers, sizeof takers);
    device->status(own, sizeof own);
    snprintf(buf, STATUS_SIZE,
             "{\"device\":\"%s\",\"firmware\":\"%s\",\"firmware_check\":%s,\"screen_lock_takers\":%s,\"elf_sha256\":\"%s\","
             "\"uptime_s\":%lld,\"reset_reason\":%d,\"last_crash\":%s,\"last_upload\":%s,\"wifi\":%s,%s,"
             "\"free_internal\":%u,\"min_internal\":%u,\"free_psram\":%u,\"min_psram\":%u,\"largest_psram\":%u}",
             device->name, esp_app_get_description()->version, fw, takers, elf, esp_timer_get_time() / 1000000,
             esp_reset_reason(), crash_report_json(), upload, net, own,
             (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned) heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned) heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
             (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    const esp_err_t ret = web_reply_json(req, buf);
    free(buf);
    return ret;
}


// Every task over a window: its share of the two cores, priority, core and the stack it never used. Waits the window
#define TASKS_MAX 48

static int task_by_handle(const TaskStatus_t *a, int n, TaskHandle_t h) {
    for (int i = 0; i < n; i++) {
        if (a[i].xHandle == h) {
            return i;
        }
    }
    return -1;
}

static esp_err_t tasks_get(httpd_req_t *req) {
    char value[16];
    const uint32_t ms = web_query(req, "ms", value, sizeof(value)) ? LV_CLAMP(100, strtoul(value, NULL, 10), 10000) : 2000;
    TaskStatus_t *a = heap_caps_malloc(2 * TASKS_MAX * sizeof(TaskStatus_t), HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    char *text = NULL;
    size_t len = 0;
    FILE *b = open_memstream(&text, &len);
    if (a == NULL || b == NULL) {
        free(a);
        if (b != NULL) {
            fclose(b);
            free(text);
        }
        return web_reply(req, "500 Internal Server Error", "text/plain", "no memory\n");
    }
    TaskStatus_t *before = a, *after = a + TASKS_MAX;
    configRUN_TIME_COUNTER_TYPE t0, t1;
    const int n0 = (int) uxTaskGetSystemState(before, TASKS_MAX, &t0);
    vTaskDelay(pdMS_TO_TICKS(ms));
    const int n1 = (int) uxTaskGetSystemState(after, TASKS_MAX, &t1);
    const double total = (double) (t1 - t0) * portNUM_PROCESSORS;
    fprintf(b, "{\"window_ms\":%lu,\"tasks\":[", (unsigned long) ms);
    for (int i = 0; i < n1; i++) {
        const int j = task_by_handle(before, n0, after[i].xHandle);
        const configRUN_TIME_COUNTER_TYPE run = after[i].ulRunTimeCounter - (j >= 0 ? before[j].ulRunTimeCounter : 0);
        const BaseType_t pinned = xTaskGetCoreID(after[i].xHandle);
        const int core = pinned == tskNO_AFFINITY ? -1 : (int) pinned;
        fprintf(b, "%s{\"name\":\"%s\",\"cpu_pct\":%.1f,\"prio\":%u,\"base_prio\":%u,\"core\":%d,"
                   "\"stack_free\":%lu}", i ? "," : "", after[i].pcTaskName, total > 0 ? run * 100.0 / total : 0.0,
                   (unsigned) after[i].uxCurrentPriority, (unsigned) after[i].uxBasePriority, core,
                   (unsigned long) after[i].usStackHighWaterMark);
    }
    fputs("]}", b);
    fclose(b);
    free(a);
    const esp_err_t r = web_reply_json(req, text ? text : "{}");
    free(text);
    return r;
}


static esp_err_t log_get(httpd_req_t *req) {
    char value[16];
    uint32_t at = web_query(req, "from", value, sizeof(value)) ? strtoul(value, NULL, 10) : 0;
    char *buf = malloc(WEB_CHUNK);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    // Up to what is logged now; lines logged while this is sent come with the next read
    const uint32_t end = log_ring_end();
    char next[16];
    snprintf(next, sizeof(next), "%lu", (unsigned long) end);
    httpd_resp_set_type(req, "text/plain");
    httpd_resp_set_hdr(req, "X-Log-Next", next);
    while (at < end) {
        uint32_t after, oldest;
        size_t n = log_ring_read(at, buf, end - at < WEB_CHUNK ? end - at : WEB_CHUNK, &after, &oldest);
        if (n == 0 || httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
            break;
        }
        at = after;
    }
    free(buf);
    return httpd_resp_send_chunk(req, NULL, 0);
}


// The screen as LVGL draws it, as a 24-bit BMP. Drawn again for the picture, a band of rows at a time from the bottom
// (a BMP's order), each under LVGL's lock: no buffer the size of the screen is needed. What changes between bands shows changed in the picture; xh.py record stops her clock meanwhile
#define SHOT_BAND 38                // rows a band

static esp_err_t screen_get(httpd_req_t *req) {
    const int32_t w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
    const uint32_t row = (uint32_t) w * 3, size = 54 + row * h;
    lv_draw_buf_t *band = lv_draw_buf_create(w, SHOT_BAND, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
    uint8_t *line = malloc(row);
    if (band == NULL || line == NULL) {
        lv_draw_buf_destroy(band);
        free(line);
        return web_reply(req, "500 Internal Server Error", "text/plain", "no memory for a picture\n");
    }
    uint8_t head[54] = {'B', 'M'};
    #define PUT32(at, v) do { head[at] = (v) & 255; head[at + 1] = ((v) >> 8) & 255; \
                              head[at + 2] = ((v) >> 16) & 255; head[at + 3] = ((v) >> 24) & 255; } while (0)
    PUT32(2, size);
    PUT32(10, 54);
    PUT32(14, 40);
    PUT32(18, (uint32_t) w);
    PUT32(22, (uint32_t) h);
    head[26] = 1;
    head[28] = 24;
    PUT32(34, row * h);
    #undef PUT32
    httpd_resp_set_type(req, "image/bmp");
    esp_err_t ret = httpd_resp_send_chunk(req, (const char *) head, sizeof(head));
    for (int32_t y1 = h; y1 > 0 && ret == ESP_OK; y1 -= SHOT_BAND) {
        const int32_t y0 = y1 - SHOT_BAND < 0 ? 0 : y1 - SHOT_BAND;
        bool drawn = false;
        screen_read_lock(true);
        if (lvgl_port_lock(1000)) {
            drawn = screen_shot_band(band, y1 - SHOT_BAND);     // the top band reaches above the screen: clipped
            lvgl_port_unlock();
        }
        screen_read_lock(false);
        if (!drawn) {
            ret = ESP_FAIL;
            break;
        }
        for (int32_t y = y1 - 1; y >= y0 && ret == ESP_OK; y--) {
            const uint16_t *px = (const uint16_t *) (band->data + (y - (y1 - SHOT_BAND)) * band->header.stride);
            for (int32_t x = 0; x < w; x++) {
                const uint16_t c = px[x];
                line[x * 3] = (uint8_t) ((c & 0x1F) << 3);
                line[x * 3 + 1] = (uint8_t) (((c >> 5) & 0x3F) << 2);
                line[x * 3 + 2] = (uint8_t) ((c >> 11) << 3);
            }
            ret = httpd_resp_send_chunk(req, (const char *) line, row);
        }
    }
    free(line);
    lv_draw_buf_destroy(band);
    return ret == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : ret;
}


// A finger for the remote control, through LVGL's own touch input as a real one goes: a press at x, y (the screen as
// it is turned now) held ms, optionally moved to to_x, to_y (a swipe), so a page can be used as a person uses it
// It wakes the screen's task as the touch chip's interrupt does, every FINGER_REPORT_MS while down and once when
// lifted, so a device that times its touches times it as a real finger
#define FINGER_REPORT_MS 10

static struct {
    lv_indev_t *indev;
    esp_timer_handle_t reports;
    lv_point_t from, to;
    int64_t start_us, end_us;   // pressed from start to end
} finger;

typedef struct {
    lv_point_t from, to;
    uint32_t hold_ms;
} finger_t;

static void put_finger(void *arg);

static void finger_report(void *arg) {
    (void) arg;
    const int64_t now = esp_timer_get_time();
    if (now < finger.start_us) {
        return;
    }
    if (device->finger_moved != NULL) {
        device->finger_moved(finger.indev);
    }
    lvgl_port_task_wake(LVGL_PORT_EVENT_TOUCH, finger.indev);
    if (now >= finger.end_us) {
        esp_timer_stop(finger.reports);     // lifted: that was its last report
    }
}

static void finger_read(lv_indev_t *indev, lv_indev_data_t *data) {
    (void) indev;
    const int64_t now = esp_timer_get_time();
    const bool down = now >= finger.start_us && now < finger.end_us;
    const float f = down && finger.end_us > finger.start_us ?
                    (float) (now - finger.start_us) / (float) (finger.end_us - finger.start_us) : 1.f;
    // LVGL turns a pointer's point by the display's rotation (lv_display_rotate_point): give it the panel's own point
    const lv_point_t l = {finger.from.x + (int32_t) ((finger.to.x - finger.from.x) * f),
                          finger.from.y + (int32_t) ((finger.to.y - finger.from.y) * f)};
    lv_display_t *d = lv_display_get_default();
    const lv_display_rotation_t turned = lv_display_get_rotation(d);
    const bool side = turned == LV_DISPLAY_ROTATION_90 || turned == LV_DISPLAY_ROTATION_270;
    const int32_t w = lv_display_get_horizontal_resolution(d), h = lv_display_get_vertical_resolution(d);
    const int32_t pw = side ? h : w, ph = side ? w : h;
    lv_point_t p = l;
    switch (turned) {
        case LV_DISPLAY_ROTATION_90: p = (lv_point_t) {l.y, ph - 1 - l.x}; break;
        case LV_DISPLAY_ROTATION_180: p = (lv_point_t) {pw - 1 - l.x, ph - 1 - l.y}; break;
        case LV_DISPLAY_ROTATION_270: p = (lv_point_t) {pw - 1 - l.y, l.x}; break;
        default: break;
    }
    data->point = p;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static esp_err_t press_post(httpd_req_t *req) {
    char x[8], y[8], tx[8], ty[8], ms[8];
    if (!web_query(req, "x", x, sizeof(x)) || !web_query(req, "y", y, sizeof(y))) {
        return web_reply(req, "400 Bad Request", "text/plain", "press?x=&y=[&to_x=&to_y=][&ms=]\n");
    }
    const bool to = web_query(req, "to_x", tx, sizeof(tx)) && web_query(req, "to_y", ty, sizeof(ty));
    const uint32_t hold = web_query(req, "ms", ms, sizeof(ms)) ? LV_CLAMP(20, strtoul(ms, NULL, 10), 5000) : 80;
    finger_t f = {.from = {atoi(x), atoi(y)}, .hold_ms = hold};
    f.to = to ? (lv_point_t) {atoi(tx), atoi(ty)} : f.from;
    if (!screen_run_wait(put_finger, &f, sizeof f, 1000)) {
        return web_reply(req, "503 Service Unavailable", "text/plain", "busy\n");
    }
    vTaskDelay(pdMS_TO_TICKS(hold + 120));            // answered once it is lifted
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static void put_finger(void *arg) {
    const finger_t *f = arg;
    if (finger.indev == NULL) {
        finger.indev = lv_indev_create();
        lv_indev_set_type(finger.indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_mode(finger.indev, LV_INDEV_MODE_EVENT);
        lv_indev_set_read_cb(finger.indev, finger_read);
        if (device->finger_made != NULL) {
            device->finger_made(finger.indev);
        }
        const esp_timer_create_args_t args = {.callback = finger_report, .name = "finger"};
        esp_timer_create(&args, &finger.reports);
    }
    esp_timer_stop(finger.reports);
    finger.from = f->from;
    finger.to = f->to;
    finger.start_us = esp_timer_get_time() + 30000;   // released first, so a press starts cleanly
    finger.end_us = finger.start_us + f->hold_ms * 1000LL;
    esp_timer_start_periodic(finger.reports, FINGER_REPORT_MS * 1000);
}


static esp_err_t restart_post(httpd_req_t *req) {
    web_reply(req, "200 OK", "text/plain", "restarting\n");
    firmware_restart_soon();
    return ESP_OK;
}


static volatile int64_t uploading_until_us;   // an upload's last piece came under 5 s ago

bool web_uploading(void) {
    return esp_timer_get_time() < uploading_until_us;
}

void web_upload_progress(size_t bytes, size_t total) {
    uploading_until_us = esp_timer_get_time() + 5000000;
    if (bytes / (256 * 1024) != (bytes - WEB_CHUNK) / (256 * 1024)) {
        ESP_LOGI(TAG, "Upload: %u of %u bytes", (unsigned) bytes, (unsigned) total);
    }
    upload_magic = UPLOAD_MAGIC;
    upload_bytes = bytes;
    upload_total = total;
}

typedef struct {
    esp_ota_handle_t handle;
    size_t at, total;
} ota_write_t;

static esp_err_t ota_sink(void *ctx, const void *data, size_t len) {
    ota_write_t *w = ctx;
    esp_err_t ret = esp_ota_write(w->handle, data, len);
    w->at += len;
    web_upload_progress(w->at, w->total);
    return ret;
}


static esp_err_t ota_post(httpd_req_t *req) {
    web_seen("a firmware upload began");
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (part == NULL || req->content_len == 0 || req->content_len > part->size) {
        return web_reply(req, "400 Bad Request", "text/plain", "no room for this firmware\n");
    }
    ESP_LOGI(TAG, "Firmware upload: %u bytes into %s", (unsigned) req->content_len, part->label);
    ota_write_t ota = {.total = req->content_len};
    web_upload_progress(0, req->content_len);
    esp_err_t ret = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &ota.handle);
    if (ret == ESP_OK) {
        ret = web_receive(req, ota_sink, &ota);
        ESP_LOGI(TAG, "Firmware received, checking it");
        esp_err_t end = esp_ota_end(ota.handle);
        ret = ret == ESP_OK ? end : ret;
    }
    if (ret == ESP_OK) {
        ret = esp_ota_set_boot_partition(part);
    }
    if (ret == ESP_ERR_OTA_ROLLBACK_INVALID_STATE) {
        return web_reply(req, "409 Conflict", "text/plain",
                     "the firmware running is still showing it works (up to 90 s after it starts): send it again then\n");
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Firmware upload failed: %s", esp_err_to_name(ret));
        return web_reply(req, "500 Internal Server Error", "text/plain", esp_err_to_name(ret));
    }
    ESP_LOGI(TAG, "Firmware written, restarting into it");
    web_reply(req, "200 OK", "text/plain", "ok, restarting\n");
    firmware_restart_soon();
    return ESP_OK;
}


static httpd_handle_t server = NULL;

bool web_running(void) {
    return server != NULL;
}

void *web_server(void) {
    return &server;
}


// Every request goes through this one, the request's own handler in user_ctx: the device is told while it is answered.
// Not the connections: a client may leave one open long after its last request
static esp_err_t answer(httpd_req_t *req) {
    esp_err_t (*handler)(httpd_req_t *) = req->user_ctx;
    if (device->busy != NULL) {
        device->busy(true);
    }
    const esp_err_t ret = handler(req);
    if (device->busy != NULL) {
        device->busy(false);
    }
    return ret;
}

void web_seen(const char *why) {
    if (device->seen != NULL) {
        device->seen(why);
    }
}


static esp_err_t serve(const httpd_uri_t *uris, size_t n) {
    for (size_t i = 0; i < n; i++) {
        httpd_uri_t u = uris[i];
        u.user_ctx = (void *) u.handler;
        u.handler = answer;
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &u), TAG, "%s", uris[i].uri);
    }
    return ESP_OK;
}


esp_err_t web_add(const httpd_uri_t *uris, size_t n, const char *help) {
    ESP_RETURN_ON_FALSE(part_count < PARTS_MAX, ESP_ERR_NO_MEM, TAG, "too many parts");
    part_help[part_count++] = help;
    return serve(uris, n);
}


esp_err_t web_start(const web_device_t *d) {
    device = d;
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = REMOTE_HTTP_PORT;
    cfg.stack_size = REMOTE_HTTP_STACK;
    cfg.task_priority = PRIO_REMOTE;
    cfg.max_uri_handlers = 64;   // ours, the device's, and the Wi-Fi set-up's while it runs
    cfg.recv_wait_timeout = 10;
    cfg.send_wait_timeout = 10;
    cfg.lru_purge_enable = true;
    ESP_RETURN_ON_ERROR(httpd_start(&server, &cfg), TAG, "start");

    static const httpd_uri_t URIS[] = {
        {.uri = "/", .method = HTTP_GET, .handler = help_get},
        {.uri = "/status", .method = HTTP_GET, .handler = status_get},
        {.uri = "/tasks", .method = HTTP_GET, .handler = tasks_get},
        {.uri = "/log", .method = HTTP_GET, .handler = log_get},
        {.uri = "/screen", .method = HTTP_GET, .handler = screen_get},
        {.uri = "/restart", .method = HTTP_POST, .handler = restart_post},
        {.uri = "/ota", .method = HTTP_POST, .handler = ota_post},
        {.uri = "/press", .method = HTTP_POST, .handler = press_post},
    };
    ESP_RETURN_ON_ERROR(serve(URIS, sizeof URIS / sizeof URIS[0]), TAG, "requests");
    ESP_RETURN_ON_ERROR(serve(d->uris, d->uri_count), TAG, "the device's requests");
    ESP_LOGI(TAG, "Remote control on port %d", REMOTE_HTTP_PORT);
    return ESP_OK;
}
