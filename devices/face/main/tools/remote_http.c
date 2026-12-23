#include "remote_http.h"

#include <ctype.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_cfg.h"
#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_spi_flash_counters.h"
#include "firmware.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_lvgl_port.h"
#include "lvgl.h"
#include "face_view.h"
#include "her_face.h"
#include "her_web.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl_display.h"
#include "esp_pm.h"
#include "speed.h"
#include "standby.h"
#include "screen.h"
#include "display_flush.h"
#include "face_pack.h"
#include "events.h"
#include "body.h"
#include "hx.h"
#include "talk_web.h"
#include "web.h"
#include "wifi.h"
#include "settings.h"
#include "settings_ui.h"
#include "settings_view.h"
#include "power_menu.h"

#define TAG "RemoteHTTP"

#define REPLY_SIZE 1024
#define SAY_MAX 2048

static const char HELP[] =
    "XiaomanHID remote control\n"
    "GET  /status                    the firmware, Wi-Fi, memory and her state\n"
    "GET  /stats                     what the display did since the previous /stats (refreshes, time, pixels; how soon\n"
    "                                it answered a finger: touch_wait, answer, stretch; flash erased and written)\n"
    "GET  /tasks?ms=2000             every task over a window: its share of both cores, priority, core, stack left\n"
    "GET  /log?from=N                the log from position N (header X-Log-Next: where the next read starts)\n"
    "GET  /standby?from=N            the screen's changes of state, a JSON line each: when (ms since start), to which\n"
    "                                state, why, and for lighting the ms to the panel lit and to its first frame\n"
    "POST /standby?face_down=1       as if she were laid face down (1) or lifted (0): her body's part, to test\n"
    "GET  /pm                        ESP-IDF's power management: its locks, who holds them, the time at each speed\n"
    "POST /wear?item=<name>          put one on, fading from what she wore; item=none&kind=accessory|makeup: none\n"
    "POST /speed?slow=0              the processor kept at full speed (1: allowed to slow when nothing needs it, the\n"
    "                                default; until the next restart)\n"
    "GET  /screen                    what the screen shows, as LVGL draws it (BMP)\n"
    "POST /say                       the body (UTF-8 text) in the speech bubble\n"
    "POST /demo?on=1                 cycle the expressions and lines by herself (on=0 stops)\n"
    "POST /touch?x=300&y=140         a touch, into her events as a real one: a tap; to_x=&to_y= a stroke to there;\n"
    "                                ms= how long the finger stayed (700 or more, without moving: a hold). On a\n"
    "                                dark screen, as a finger there, it only lights the screen\n"
    "POST /rotate?deg=270            turn the screen: 0 or 180 portrait, 90 or 270 landscape (kept; it no longer turns\n"
    "                                with gravity); auto=1: it turns with gravity again\n"
    "GET  /body                      her body: gravity (m/s², the IMU's axes), stillness, asleep, knocks, shakes, pickups\n"
    "POST /event?what=...            an event in words, into her events, to test (URL-encoded: \"you were shaken\")\n"
    "POST /imu?id=30&us=100000       start an SH-2 sensor of the IMU (id in decimal), for finding out what it can do;\n"
    "                                us=0 only reads its newest report; specific=0x1FE its own word. The log shows\n"
    "                                \"Sensor Config, <id>\" if the IMU takes it\n"
    "POST /tear_free?on=0            each area waits for the panel's scan (1) or is sent at once (0, the default)\n"
    "POST /ota                       the body is a new firmware (build/XiaomanHID.bin); restarts into it\n"
    "POST /face                      the body is a new face (tools/face_bake/board/<name>.bin); restarts\n"
    "POST /restart\n"
    "POST /press?x=&y=[&to_x=&to_y=][&ms=80]  a finger on the screen as it is turned now, through LVGL's touch\n"
    "                                input (a press, a hold, a swipe): pages used as a person uses them. On a\n"
    "                                dark screen, as a finger there, it only lights the screen\n"
    "POST /ui?show=menu              what is over her face, to look at it (GET /screen): menu (the power button's),\n"
    "                                settings (page=Her opens a page; row=N opens its row N), setup (the Wi-Fi set-up's QR\n"
    "                                code), or face (all closed).\n"
    "                                It changes no setting\n"
    "GET  /settings                  a page of her settings, the same as on the device (ADR-009)\n"
    "GET  /settings/list             every setting as JSON: key, page, label, about, kind, careful (ask: its\n"
    "                                question, %s the new value), value, choices\n"
    "POST /settings?key=her.agent    the body is the new value (\"on\", a choice's label, typed text); an action is done\n";


static esp_err_t stats_get(httpd_req_t *req) {
    char shared[REPLY_SIZE], buf[REPLY_SIZE + 512];
    display_stats_describe(shared, sizeof shared);
    display_flush_timing_t t;
    display_flush_take_timing(&t);
    const esp_flash_counters_t f = *esp_flash_get_counters();     // what was written to flash, and how long it held
    esp_flash_reset_counters();
    snprintf(buf, sizeof(buf),
             "{%s,\"flushes\":%lu,\"write_avg_us\":%lu,\"write_max_us\":%lu,\"te_wait_avg_us\":%lu,\"te_wait_max_us\":%lu,"
             "\"flash_erases\":%lu,\"flash_erase_us\":%lu,\"flash_writes\":%lu,\"flash_write_bytes\":%lu,"
             "\"flash_write_us\":%lu}",
             shared, (unsigned long) t.frames, (unsigned long) t.write_avg_us, (unsigned long) t.write_max_us,
             (unsigned long) t.te_wait_avg_us, (unsigned long) t.te_wait_max_us, (unsigned long) f.erase.count,
             (unsigned long) f.erase.time, (unsigned long) f.write.count, (unsigned long) f.write.bytes,
             (unsigned long) f.write.time);
    return web_reply_json(req, buf);
}


// The screen's changes of state, a record a line (ADR-012, standby.h)
static esp_err_t standby_get(httpd_req_t *req) {
    return web_lines_get(req, standby_read, 24 * 1024, "application/x-ndjson; charset=utf-8", "X-Standby-Next");
}


// Stands in for her body lying face down (face_down=1) or lifted (0), as /touch for a finger: to test the screen's
// states without hands
static esp_err_t standby_post(httpd_req_t *req) {
    char value[8];
    if (!web_query(req, "face_down", value, sizeof(value))) {
        return web_reply(req, "400 Bad Request", "text/plain", "face_down=1 or 0\n");
    }
    standby_face_down(value[0] == '1');
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


// The processor allowed to slow when nothing needs it (slow=1, the default) or kept at full speed (slow=0)
static esp_err_t speed_post(httpd_req_t *req) {
    char value[8];
    if (!web_query(req, "slow", value, sizeof(value))) {
        return web_reply(req, "400 Bad Request", "text/plain", "slow=1 or 0\n");
    }
    speed_slow(value[0] == '1');
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


// Put on an item of her wardrobe (item=<name>), or take off her accessory or makeup (item=none&kind=accessory|makeup)
static esp_err_t wear_post(httpd_req_t *req) {
    static const char *const KEYS[WEAR_KINDS] = {"wardrobe.outfit", "wardrobe.accessory", "wardrobe.makeup"};
    standby_show("the remote control dressed her");      // something to show: the screen lights (ADR-012)
    char item[32], kind_name[16], err[96], list[512];
    if (!web_query(req, "item", item, sizeof(item))) {
        return web_reply(req, "400 Bad Request", "text/plain",
                     "item=<name> (GET /wardrobe), or item=none&kind=accessory|makeup\n");
    }
    // Its kind by which list has it ("none": by kind=, an accessory if not given); put on by the settings' task, which
    // may read flash
    wear_kind_t kind = WEAR_ACCESSORY;
    if (!strcmp(item, "none")) {
        if (web_query(req, "kind", kind_name, sizeof(kind_name)) && !strcmp(kind_name, "makeup")) {
            kind = WEAR_MAKEUP;
        }
    } else {
        for (int k = 0; k < WEAR_KINDS; k++) {
            const int n = her_face_wardrobe_items((wear_kind_t) k, list, sizeof list);
            for (const char *o = list; n > 0 && *o; o += strlen(o) + 1) {
                if (!strcmp(o, item)) {
                    kind = (wear_kind_t) k;
                }
            }
        }
    }
    if (!settings_set_by(KEYS[kind], item, "the remote control", err, sizeof err)) {
        return web_reply(req, "400 Bad Request", "text/plain", err);
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


// ESP-IDF's power management locks: who holds the processor's speed (ADR-012)
static esp_err_t pm_get(httpd_req_t *req) {
    char *buf = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    if (f == NULL) {
        return httpd_resp_send_500(req);
    }
    esp_pm_dump_locks(f);
    fclose(f);
    httpd_resp_set_type(req, "text/plain");
    const esp_err_t ret = httpd_resp_send(req, buf, len);
    free(buf);
    return ret;
}


static esp_err_t say_post(httpd_req_t *req) {
    standby_show("the remote control put words in the bubble");      // something to show: the screen lights (ADR-012)
    char *text = web_message_body(req, SAY_MAX, "say 1 to 2048 bytes\n");
    if (text == NULL) {
        return ESP_OK;
    }
    face_view_say(text);
    free(text);
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t demo_post(httpd_req_t *req) {
    standby_show("the remote control started her demo");      // something to show: the screen lights (ADR-012)
    char on[4] = "1";
    web_query(req, "on", on, sizeof(on));
    face_view_demo(on[0] != '0');
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t rotate_post(httpd_req_t *req) {
    standby_show("the remote control turned the screen");      // something to show: the screen lights (ADR-012)
    char deg[8], on[4];
    if (web_query(req, "auto", on, sizeof(on))) {
        body_auto_rotate(on[0] != '0');
        return web_reply(req, "200 OK", "text/plain", "ok\n");
    }
    if (!web_query(req, "deg", deg, sizeof(deg)) || !face_view_rotate(atoi(deg))) {
        return web_reply(req, "400 Bad Request", "text/plain", "deg is 0, 90, 180 or 270; or auto=1\n");
    }
    body_auto_rotate(false);
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t body_get(httpd_req_t *req) {
    char buf[256];
    body_status(buf, sizeof(buf));
    return web_reply(req, "200 OK", "application/json", buf);
}


static esp_err_t imu_post(httpd_req_t *req) {
    char id[8] = "", us[12] = "0", specific[12] = "0", buf[160];
    if (!web_query(req, "id", id, sizeof(id))) {
        return web_reply(req, "400 Bad Request", "text/plain", "id is an SH-2 sensor id, in decimal\n");
    }
    web_query(req, "us", us, sizeof(us));
    web_query(req, "specific", specific, sizeof(specific));
    body_probe(atoi(id), (uint32_t) strtoul(us, NULL, 10), (uint32_t) strtoul(specific, NULL, 0), buf, sizeof(buf));
    return web_reply(req, "200 OK", "application/json", buf);
}


// A query value as written: %XX and '+' decoded
static void url_decode(const char *in, char *out, size_t size) {
    size_t n = 0;
    for (; *in && n + 1 < size; in++) {
        if (*in == '%' && isxdigit((unsigned char) in[1]) && isxdigit((unsigned char) in[2])) {
            const char hex[3] = {in[1], in[2], 0};
            out[n++] = (char) strtol(hex, NULL, 16);
            in += 2;
        } else {
            out[n++] = *in == '+' ? ' ' : *in;
        }
    }
    out[n] = '\0';
}


static esp_err_t event_post(httpd_req_t *req) {
    char what[288], decoded[288];
    if (!web_query(req, "what", what, sizeof(what))) {
        return web_reply(req, "400 Bad Request", "text/plain", "what: the event in words, as \"you were ...\" goes on\n");
    }
    url_decode(what, decoded, sizeof(decoded));
    events_add("%s", decoded);
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t tear_free_post(httpd_req_t *req) {
    char on[4] = "1";
    web_query(req, "on", on, sizeof(on));
    display_flush_set_tear_free(on[0] != '0');
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


// A touch, as a finger would make it: from x, y on the screen as she is drawn, to to_x, to_y, ms long
static esp_err_t touch_post(httpd_req_t *req) {
    char x[8], y[8], tx[8], ty[8], ms[8];
    if (!web_query(req, "x", x, sizeof(x)) || !web_query(req, "y", y, sizeof(y))) {
        return web_reply(req, "400 Bad Request", "text/plain", "touch?x=&y=[&to_x=&to_y=][&ms=]\n");
    }
    const bool to = web_query(req, "to_x", tx, sizeof(tx)) && web_query(req, "to_y", ty, sizeof(ty));
    if (!face_view_touch(atoi(x), atoi(y), to ? atoi(tx) : atoi(x), to ? atoi(ty) : atoi(y),
                         web_query(req, "ms", ms, sizeof(ms)) ? strtoul(ms, NULL, 10) : 100)) {
        return web_reply(req, "503 Service Unavailable", "text/plain", "no face\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


typedef struct {
    char show[10], page[24];
    int8_t row;     // -1: none
    bool ok;
} ui_ask_t;

static void ui_show(void *arg) {
    ui_ask_t *u = arg;
    u->ok = true;
    power_menu_show(!strcmp(u->show, "menu"));
    settings_view_show(!strcmp(u->show, "settings"));
    if (!strcmp(u->show, "setup")) {
        settings_view_show_setup(false);   // the Wi-Fi set-up's page, as a start with no network offers it
    }
    if (!strcmp(u->show, "settings") && u->page[0]) {
        u->ok = settings_ui_test_open(u->page);
    }
    if (u->ok && !strcmp(u->show, "settings") && u->row >= 0) {
        u->ok = settings_ui_test_row(u->row);
    }
}

static esp_err_t ui_post(httpd_req_t *req) {
    standby_show("the remote control opened a page");      // something to show: the screen lights (ADR-012)
    ui_ask_t u = {.row = -1};
    char row[8];
    if (!web_query(req, "show", u.show, sizeof u.show)) {
        return web_reply(req, "400 Bad Request", "text/plain", "ui?show=menu|settings|face\n");
    }
    if (!web_query(req, "page", u.page, sizeof u.page)) {
        u.page[0] = '\0';
    }
    if (web_query(req, "row", row, sizeof row)) {
        u.row = (int8_t) atoi(row);
    }
    if (!screen_run_wait(ui_show, &u, sizeof u, 2000)) {
        return httpd_resp_send_500(req);
    }
    return u.ok ? web_reply(req, "200 OK", "text/plain", "ok\n") : web_reply(req, "404 Not Found", "text/plain", "no such page or row\n");
}


extern const char settings_page_start[] asm("_binary_settings_page_html_start");
extern const char settings_page_end[] asm("_binary_settings_page_html_end");

static esp_err_t settings_page_get(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, settings_page_start, settings_page_end - settings_page_start);
}


static esp_err_t settings_list_get(httpd_req_t *req) {
    static const char *const KINDS[] = {"switch", "choice", "text", "number", "action", "status", "secret"};
    size_t n;
    const setting_t *all = settings_all(&n);
    buf_t b = {0};
    char value[160], choices[640];
    buf_puts(&b, "[");
    for (size_t i = 0; i < n; i++) {
        const setting_t *s = &all[i];
        value[0] = '\0';
        if (s->get) {
            s->get(value, sizeof value);
        }
        buf_printf(&b, "%s{\"key\":\"%s\",\"page\":\"%s\",\"label\":", i ? "," : "", s->key, s->page);
        buf_json_str(&b, s->label, strlen(s->label));
        buf_puts(&b, ",\"about\":");
        buf_json_str(&b, s->about, strlen(s->about));
        if (s->ask != NULL) {
            buf_puts(&b, ",\"ask\":");
            buf_json_str(&b, s->ask, strlen(s->ask));
        }
        buf_printf(&b, ",\"kind\":\"%s\",\"careful\":%s,\"value\":", KINDS[s->kind], s->careful ? "true" : "false");
        buf_json_str(&b, value, strlen(value));
        buf_puts(&b, ",\"choices\":[");
        const int count = s->choices ? s->choices(choices, sizeof choices) : 0;
        const char *c = choices;
        for (int k = 0; k < count; k++, c += strlen(c) + 1) {
            if (k) {
                buf_puts(&b, ",");
            }
            buf_json_str(&b, c, strlen(c));
        }
        buf_puts(&b, "]}");
    }
    buf_puts(&b, "]");
    const esp_err_t r = b.oom ? httpd_resp_send_500(req) : web_reply_json(req, b.p);
    buf_free(&b);
    return r;
}


static esp_err_t settings_post(httpd_req_t *req) {
    char key[32], value[160], err[120];
    if (!web_query(req, "key", key, sizeof key)) {
        return web_reply(req, "400 Bad Request", "text/plain", "settings?key=... with the value as the body\n");
    }
    if (!web_text_body(req, value, sizeof value)) {     // empty: a value too (a key cleared)
        return web_reply(req, "400 Bad Request", "text/plain", "a value of under 160 bytes\n");
    }
    if (!settings_set(key, value, err, sizeof err)) {
        return web_reply(req, "400 Bad Request", "text/plain", err);
    }
    ESP_LOGI(TAG, "Setting %s changed", key);
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


// A face's first bytes (its mark and its count of images) are written last, once all of it has come: an upload cut
// short leaves no face ("No face ... upload one"), not the start of one with blank layers after it
#define FACE_HEAD 16

typedef struct {
    const esp_partition_t *part;
    size_t at, total;
    uint8_t head[FACE_HEAD];
} face_write_t;

static esp_err_t face_sink(void *ctx, const void *data, size_t len) {
    face_write_t *w = ctx;
    const uint8_t *p = data;
    if (w->at < FACE_HEAD) {
        const size_t k = len < FACE_HEAD - w->at ? len : FACE_HEAD - w->at;
        memcpy(w->head + w->at, p, k);
        w->at += k;
        p += k;
        len -= k;
    }
    const esp_err_t ret = len > 0 ? esp_partition_write(w->part, w->at, p, len) : ESP_OK;
    w->at += len;
    web_upload_progress(w->at, w->total);
    return ret;
}


static esp_err_t face_post(httpd_req_t *req) {
    standby_show("a face upload began");      // something to show: the screen lights (ADR-012)
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "face");
    if (part == NULL || req->content_len < 16 || req->content_len > part->size) {
        return web_reply(req, "400 Bad Request", "text/plain", "no room for this face\n");
    }
    ESP_LOGI(TAG, "Face upload: %u bytes", (unsigned) req->content_len);
    // The screen draws from the partition: take the face off it before the partition changes
    face_view_stop("Updating her face...");
    const size_t erase = (req->content_len + part->erase_size - 1) / part->erase_size * part->erase_size;
    esp_err_t ret = esp_partition_erase_range(part, 0, erase);
    face_write_t w = {.part = part, .at = 0, .total = req->content_len};
    web_upload_progress(0, req->content_len);
    if (ret == ESP_OK) {
        ret = web_receive(req, face_sink, &w);
    }
    if (ret == ESP_OK) {
        ret = w.at == req->content_len ? esp_partition_write(part, 0, w.head, FACE_HEAD) : ESP_ERR_INVALID_SIZE;
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Face upload failed: %s", esp_err_to_name(ret));
        web_reply(req, "500 Internal Server Error", "text/plain", esp_err_to_name(ret));
    } else {
        ESP_LOGI(TAG, "Face written, restarting");
        web_reply(req, "200 OK", "text/plain", "ok, restarting\n");
    }
    firmware_restart_soon();
    return ESP_OK;
}


// Its own part of /status
static void status_own(char *out, size_t size) {
    char face[384], screen[320], speed[160];
    face_view_status(face, sizeof(face));
    standby_describe(screen, sizeof screen);
    speed_describe(speed, sizeof speed);
    snprintf(out, size, "\"screen\":%s,\"speed\":%s,\"her\":%s", screen, speed, face);
}

// The processor at full speed while a request is answered (ADR-012)
static void busy(bool on) {
    speed_hold(SPEED_WEB, on);
}


esp_err_t remote_http_start(void) {
    static const httpd_uri_t URIS[] = {
        {.uri = "/stats", .method = HTTP_GET, .handler = stats_get},
        {.uri = "/standby", .method = HTTP_GET, .handler = standby_get},
        {.uri = "/standby", .method = HTTP_POST, .handler = standby_post},
        {.uri = "/pm", .method = HTTP_GET, .handler = pm_get},
        {.uri = "/wear", .method = HTTP_POST, .handler = wear_post},
        {.uri = "/speed", .method = HTTP_POST, .handler = speed_post},
        {.uri = "/say", .method = HTTP_POST, .handler = say_post},
        {.uri = "/demo", .method = HTTP_POST, .handler = demo_post},
        {.uri = "/rotate", .method = HTTP_POST, .handler = rotate_post},
        {.uri = "/body", .method = HTTP_GET, .handler = body_get},
        {.uri = "/imu", .method = HTTP_POST, .handler = imu_post},
        {.uri = "/event", .method = HTTP_POST, .handler = event_post},
        {.uri = "/tear_free", .method = HTTP_POST, .handler = tear_free_post},
        {.uri = "/touch", .method = HTTP_POST, .handler = touch_post},
        {.uri = "/face", .method = HTTP_POST, .handler = face_post},
        {.uri = "/ui", .method = HTTP_POST, .handler = ui_post},
        {.uri = "/settings", .method = HTTP_GET, .handler = settings_page_get},
        {.uri = "/settings/list", .method = HTTP_GET, .handler = settings_list_get},
        {.uri = "/settings", .method = HTTP_POST, .handler = settings_post},
    };
    static const web_device_t DEVICE = {
        .name = "face", .help = HELP, .uris = URIS, .uri_count = sizeof URIS / sizeof URIS[0], .status = status_own,
        .busy = busy, .seen = standby_show, .finger_made = display_probe_indev, .finger_moved = display_probe_touched,
    };
    ESP_RETURN_ON_ERROR(web_start(&DEVICE), TAG, "start");
    ESP_RETURN_ON_ERROR(her_web_start(), TAG, "requests about her");
    ESP_RETURN_ON_ERROR(talk_web_start(), TAG, "requests to talk to her");
    speed_hold(SPEED_WEB, false);    // speed_start held it until the server says itself when it is busy
    return ESP_OK;
}
