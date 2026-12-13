#include "remote_http.h"

#include <ctype.h>

#include <stdio.h>
#include <stdlib.h>
#include <dirent.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "log_ring.h"
#include "lvgl_display.h"
#include "rtt.h"
#include "esp_pm.h"
#include "speed.h"
#include "standby.h"
#include "screen.h"
#include "display_flush.h"
#include "her.h"
#include "plat.h"
#include "hx.h"
#include "crash_report.h"
#include "screen_shot.h"
#include "questions.h"
#include "face_pack.h"
#include "events.h"
#include "body.h"
#include "wifi.h"
#include "settings.h"
#include "settings_ui.h"
#include "settings_view.h"
#include "power_menu.h"
#include "hx.h"

#define TAG "RemoteHTTP"

#define REPLY_SIZE 1024
#define CHUNK 4096
#define SAY_MAX 2048
#define RESTART_DELAY_MS 500

// How far the last upload got, kept across a reset (RTC memory survives everything but a power cut), so an upload
// that ended in a reset says where
#define UPLOAD_MAGIC 0x55504c44u   // "UPLD"
RTC_NOINIT_ATTR static uint32_t upload_magic, upload_bytes, upload_total;


static const char HELP[] =
    "XiaomanHID remote control\n"
    "GET  /status                    the firmware, Wi-Fi, memory and her state\n"
    "GET  /stats                     what the display did since the previous /stats (refreshes, time, pixels; how soon\n"
    "                                it answered a finger: touch_wait, answer, stretch; flash erased and written)\n"
    "GET  /tasks?ms=2000             every task over a window: its share of both cores, priority, core, stack left\n"
    "GET  /log?from=N                the log from position N (header X-Log-Next: where the next read starts)\n"
    "GET  /events?from=N             what happened to her from position N, in words, a line each \"HH:MM:SS what\"\n"
    "                                (header X-Events-Next: where the next read starts): touches, knocks, pickups...\n"
    "GET  /rtt?from=N                her round trip, a JSON line per turn of hers: ms from what started it (an event,\n"
    "                                a chat message) to her turn, her engine's first token, and each thing she showed\n"
    "                                (think: the thinking face, face: her own, words: the bubble) asked, applied and\n"
    "                                first drawn; dark: the screen was dark then (header X-Rtt-Next)\n"
    "GET  /standby?from=N            the screen's changes of state, a JSON line each: when (ms since start), to which\n"
    "                                state, why, and for lighting the ms to the panel lit and to its first frame\n"
    "POST /standby?face_down=1       as if she were laid face down (1) or lifted (0): her body's part, to test\n"
    "GET  /pm                        ESP-IDF's power management: its locks, who holds them, the time at each speed\n"
    "GET  /wardrobe                  her wardrobe (ADR-013): what she wears, and each outfit, accessory and makeup\n"
    "POST /wear?item=<name>          put one on, fading from what she wore; item=none&kind=accessory|makeup: none\n"
    "POST /speed?slow=0              the processor kept at full speed (1: allowed to slow when nothing needs it, the\n"
    "                                default; until the next restart)\n"
    "POST /ask                       a question on her screen, body JSON {\"question\":\"Tea or coffee?\",\"answers\":\n"
    "                                [\"tea\",\"coffee\"],\"default\":\"tea\",\"seconds\":60}: up to 4 answers to tap\n"
    "                                (none: typed in the chat page), the default standing if nobody answers in time,\n"
    "                                open 10-600 s; returns {\"id\":N} at once, the answer comes in /events\n"
    "GET  /questions                 the open questions, as JSON\n"
    "POST /answer?id=N               answers one, the answer in the body\n"
    "GET  /screen                    what the screen shows, as LVGL draws it (BMP)\n"
    "GET  /faces                     what her face can show: lines \"face<TAB>name<TAB>what it shows\", then\n"
    "                                \"look<TAB>name\" (from her face pack)\n"
    "POST /express?name=smile        one of her faces (GET /faces)\n"
    "POST /look?dir=left&ms=2000     left right up down centre\n"
    "POST /say                       the body (UTF-8 text) in the speech bubble\n"
    "POST /demo?on=1                 cycle the expressions and lines by herself (on=0 stops)\n"
    "POST /touch?x=300&y=140         a touch, into her events as a real one: a tap; to_x=&to_y= a stroke to there;\n"
    "                                ms= how long the finger stayed (700 or more, without moving: a hold)\n"
    "POST /clock?run=0               stop her clock (run=1 runs it); step=50 moves it 50 ms on, to record frames;\n"
    "                                run=0&seed=N also puts her at rest with fixed random choices (tools/face_bake/animate.py)\n"
    "POST /rotate?deg=270            turn the screen: 0 or 180 portrait, 90 or 270 landscape (kept; it no longer turns\n"
    "                                with gravity); auto=1: it turns with gravity again\n"
    "GET  /body                      her body: gravity (m/s², the IMU's axes), stillness, asleep, knocks, shakes, pickups\n"
    "POST /nudge?x=150               push her bangs across (px/s), to see them swing\n"
    "POST /event?what=...            an event in words, into her events, to test (URL-encoded: \"you were shaken\")\n"
    "POST /imu?id=30&us=100000       start an SH-2 sensor of the IMU (id in decimal), for finding out what it can do;\n"
    "                                us=0 only reads its newest report; specific=0x1FE its own word. The log shows\n"
    "                                \"Sensor Config, <id>\" if the IMU takes it\n"
    "POST /tear_free?on=0            each area waits for the panel's scan (1) or is sent at once (0, the default)\n"
    "POST /ota                       the body is a new firmware (build/XiaomanHID.bin); restarts into it\n"
    "POST /face                      the body is a new face (tools/face_bake/board/<name>.bin); restarts\n"
    "POST /restart\n"
    "POST /her?on=0                  her own agent off: nothing on the unit answers her events or the chat, for\n"
    "                                another agent to drive her (on=1: on again; kept across restarts). GET: on or off\n"
    "POST /press?x=&y=[&to_x=&to_y=][&ms=80]  a finger on the screen as it is turned now, through LVGL's touch\n"
    "                                input (a press, a hold, a swipe): pages used as a person uses them\n"    "POST /ui?show=menu              what is over her face, to look at it (GET /screen): menu (the power button's),\n"
    "                                settings (page=Her opens a page; row=N opens its row N), setup (the Wi-Fi set-up's QR\n"
    "                                code), or face (all closed).\n"
    "                                It changes no setting\n"
    "GET  /settings                  a page of her settings, the same as on the device (ADR-009)\n"
    "GET  /settings/list             every setting as JSON: key, page, label, about, kind, careful (ask: its\n"
    "                                question, %s the new value), value, choices\n"
    "POST /settings?key=her.agent    the body is the new value (\"on\", a choice's label, typed text); an action is done\n"
    "GET  /chat                      a page to talk to her (her agent harness)\n"
    "POST /chat                      the body is a message for her, or /status, /compact, /reload\n"
    "GET  /chat/log?from=N           the chat from position N (headers X-Chat-Next, X-Busy)\n"
    "GET  /file?path=settings.json   a file of her storage (/h): her settings, data/conv/000001.jsonl, ...\n"
    "PUT  /file?path=settings.json   the body replaces that file (up to 2 MB; its folders are made)\n"
    "DELETE /file?path=...           removes that file\n"
    "GET  /files                     every file of her storage, with its size, as JSON\n";


static esp_err_t reply(httpd_req_t *req, const char *status, const char *type, const char *body) {
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, type);
    return httpd_resp_sendstr(req, body);
}


static esp_err_t reply_json(httpd_req_t *req, const char *json) {
    return reply(req, "200 OK", "application/json", json);
}


static bool query(httpd_req_t *req, const char *key, char *value, size_t size) {
    char q[128];
    return httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
           httpd_query_key_value(q, key, value, size) == ESP_OK;
}


static void restart_task(void *arg) {
    (void) arg;
    vTaskDelay(pdMS_TO_TICKS(RESTART_DELAY_MS));
    esp_restart();
}


static void restart_soon(void) {
    xTaskCreate(restart_task, "restart", 2048, NULL, 5, NULL);
}


static esp_err_t help_get(httpd_req_t *req) {
    return reply(req, "200 OK", "text/plain", HELP);
}


static esp_err_t status_get(httpd_req_t *req) {
    char *buf = malloc(2 * REPLY_SIZE);
    char face[384], net[128], elf[17], upload[64] = "null", fw[160];
    if (upload_magic == UPLOAD_MAGIC) {
        snprintf(upload, sizeof(upload), "{\"bytes\":%lu,\"of\":%lu}", (unsigned long) upload_bytes,
                 (unsigned long) upload_total);
    }
    esp_app_get_elf_sha256(elf, sizeof(elf));
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    face_view_status(face, sizeof(face));
    wifi_status(net, sizeof(net));
    firmware_status(fw, sizeof(fw));
    char takers[160], screen[320], speed[160];
    screen_lock_takers(takers, sizeof takers);
    standby_describe(screen, sizeof screen);
    speed_describe(speed, sizeof speed);
    snprintf(buf, 2 * REPLY_SIZE,
             "{\"firmware\":\"%s\",\"firmware_check\":%s,\"screen_lock_takers\":%s,\"elf_sha256\":\"%s\",\"uptime_s\":%lld,\"reset_reason\":%d,\"last_crash\":%s,\"last_upload\":%s,\"wifi\":%s,\"screen\":%s,\"speed\":%s,\"her\":%s,"
             "\"free_internal\":%u,\"min_internal\":%u,\"free_psram\":%u,\"min_psram\":%u,\"largest_psram\":%u}",
             esp_app_get_description()->version, fw, takers, elf, esp_timer_get_time() / 1000000, esp_reset_reason(), crash_report_json(), upload, net,
             screen, speed, face,
             (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned) heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned) heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
             (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    esp_err_t ret = reply_json(req, buf);
    free(buf);
    return ret;
}


static esp_err_t stats_get(httpd_req_t *req) {
    display_stats_t s;
    display_stats_take(&s);
    display_flush_timing_t t;
    display_flush_take_timing(&t);
    const esp_flash_counters_t f = *esp_flash_get_counters();     // what was written to flash, and how long it held
    esp_flash_reset_counters();
    const uint32_t screen = DISP_H_RES_PIXEL * DISP_V_RES_PIXEL;
    char buf[REPLY_SIZE];
    snprintf(buf, sizeof(buf),
             "{\"window_ms\":%lu,\"refreshes\":%lu,\"refresh_avg_us\":%lu,\"refresh_max_us\":%lu,"
             "\"render_avg_us\":%lu,\"render_max_us\":%lu,\"flushed_px\":%llu,\"flushed_max_px\":%lu,"
             "\"full_flushes\":%lu,\"screen_px\":%lu,\"flushes\":%lu,\"write_avg_us\":%lu,\"write_max_us\":%lu,"
             "\"te_wait_avg_us\":%lu,\"te_wait_max_us\":%lu,\"touch_reads\":%lu,\"touch_wait_avg_us\":%lu,"
             "\"touch_wait_max_us\":%lu,\"answers\":%lu,\"answer_avg_us\":%lu,\"answer_max_us\":%lu,\"unanswered\":%lu,"
             "\"stretch_max_us\":%lu,\"long_stretches\":%lu,\"flash_erases\":%lu,\"flash_erase_us\":%lu,"
             "\"flash_writes\":%lu,\"flash_write_bytes\":%lu,\"flash_write_us\":%lu,\"flush_calls\":%lu,"
             "\"flush_call_us\":%lu,\"flush_wait_us\":%lu}",
             (unsigned long) s.window_ms, (unsigned long) s.refreshes, (unsigned long) s.refresh_avg_us,
             (unsigned long) s.refresh_max_us, (unsigned long) s.render_avg_us, (unsigned long) s.render_max_us,
             (unsigned long long) s.flushed_px, (unsigned long) s.flushed_max_px, (unsigned long) s.full_flushes,
             (unsigned long) screen, (unsigned long) t.frames, (unsigned long) t.write_avg_us,
             (unsigned long) t.write_max_us, (unsigned long) t.te_wait_avg_us, (unsigned long) t.te_wait_max_us,
             (unsigned long) s.touch_reads, (unsigned long) s.touch_wait_avg_us, (unsigned long) s.touch_wait_max_us,
             (unsigned long) s.answers, (unsigned long) s.answer_avg_us, (unsigned long) s.answer_max_us,
             (unsigned long) s.unanswered, (unsigned long) s.stretch_max_us, (unsigned long) s.long_stretches,
             (unsigned long) f.erase.count, (unsigned long) f.erase.time, (unsigned long) f.write.count,
             (unsigned long) f.write.bytes, (unsigned long) f.write.time, (unsigned long) s.flush_calls,
             (unsigned long) s.flush_call_us, (unsigned long) s.flush_wait_us);
    return reply_json(req, buf);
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
    const uint32_t ms = query(req, "ms", value, sizeof(value)) ? LV_CLAMP(100, strtoul(value, NULL, 10), 10000) : 2000;
    TaskStatus_t *a = heap_caps_malloc(2 * TASKS_MAX * sizeof(TaskStatus_t), HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    buf_t b = {0};
    if (a == NULL) {
        return reply(req, "500 Internal Server Error", "text/plain", "no memory\n");
    }
    TaskStatus_t *before = a, *after = a + TASKS_MAX;
    configRUN_TIME_COUNTER_TYPE t0, t1;
    const int n0 = (int) uxTaskGetSystemState(before, TASKS_MAX, &t0);
    vTaskDelay(pdMS_TO_TICKS(ms));
    const int n1 = (int) uxTaskGetSystemState(after, TASKS_MAX, &t1);
    const double total = (double) (t1 - t0) * portNUM_PROCESSORS;
    buf_printf(&b, "{\"window_ms\":%lu,\"tasks\":[", (unsigned long) ms);
    for (int i = 0; i < n1; i++) {
        const int j = task_by_handle(before, n0, after[i].xHandle);
        const configRUN_TIME_COUNTER_TYPE run = after[i].ulRunTimeCounter - (j >= 0 ? before[j].ulRunTimeCounter : 0);
        const BaseType_t pinned = xTaskGetCoreID(after[i].xHandle);
        const int core = pinned == tskNO_AFFINITY ? -1 : (int) pinned;
        buf_printf(&b, "%s{\"name\":\"%s\",\"cpu_pct\":%.1f,\"prio\":%u,\"base_prio\":%u,\"core\":%d,"
                   "\"stack_free\":%lu}", i ? "," : "", after[i].pcTaskName, total > 0 ? run * 100.0 / total : 0.0,
                   (unsigned) after[i].uxCurrentPriority, (unsigned) after[i].uxBasePriority, core,
                   (unsigned long) after[i].usStackHighWaterMark);
    }
    buf_puts(&b, "]}");
    free(a);
    const esp_err_t r = reply_json(req, b.p ? b.p : "{}");
    buf_free(&b);
    return r;
}


static esp_err_t log_get(httpd_req_t *req) {
    char value[16];
    uint32_t at = query(req, "from", value, sizeof(value)) ? strtoul(value, NULL, 10) : 0;
    char *buf = malloc(CHUNK);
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
        size_t n = log_ring_read(at, buf, end - at < CHUNK ? end - at : CHUNK, &after, &oldest);
        if (n == 0 || httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
            break;
        }
        at = after;
    }
    free(buf);
    return httpd_resp_send_chunk(req, NULL, 0);
}


// The screen as LVGL draws it, as a 24-bit BMP. Drawn again for the picture, a band of rows at a time from the bottom
// (a BMP's order), each under LVGL's lock: a buffer the size of the screen (255 KB) would be the firmware's largest
// use of PSRAM. What changes between bands shows changed in the picture; xh.py record stops her clock meanwhile
#define SHOT_BAND 38                // rows a band: 456 / 12

static esp_err_t screen_get(httpd_req_t *req) {
    const int32_t w = lv_display_get_horizontal_resolution(NULL), h = lv_display_get_vertical_resolution(NULL);
    const uint32_t row = (uint32_t) w * 3, size = 54 + row * h;
    lv_draw_buf_t *band = lv_draw_buf_create(w, SHOT_BAND, LV_COLOR_FORMAT_RGB565, LV_STRIDE_AUTO);
    uint8_t *line = malloc(row);
    if (band == NULL || line == NULL) {
        lv_draw_buf_destroy(band);
        free(line);
        return reply(req, "500 Internal Server Error", "text/plain", "no memory for a picture\n");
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


static esp_err_t events_get(httpd_req_t *req) {
    char value[16];
    const uint32_t from = query(req, "from", value, sizeof(value)) ? strtoul(value, NULL, 10) : 0;
    char *buf = malloc(CHUNK);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    uint32_t next;
    const size_t n = events_read(from, buf, CHUNK, &next);
    char at[16];
    snprintf(at, sizeof(at), "%lu", (unsigned long) next);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "X-Events-Next", at);
    const esp_err_t ret = httpd_resp_send(req, buf, n);
    free(buf);
    return ret;
}


// Her round trip, a record a line (ADR-012, rtt.h)
#define RTT_CHUNK (24 * 1024)
static esp_err_t rtt_get(httpd_req_t *req) {
    char value[16];
    const uint32_t from = query(req, "from", value, sizeof(value)) ? strtoul(value, NULL, 10) : 0;
    char *buf = heap_caps_malloc(RTT_CHUNK, MALLOC_CAP_SPIRAM);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    uint32_t next;
    const size_t n = rtt_read(from, buf, RTT_CHUNK, &next);
    char at[16];
    snprintf(at, sizeof(at), "%lu", (unsigned long) next);
    httpd_resp_set_type(req, "application/x-ndjson; charset=utf-8");
    httpd_resp_set_hdr(req, "X-Rtt-Next", at);
    const esp_err_t ret = httpd_resp_send(req, buf, n);
    free(buf);
    return ret;
}


// The screen's changes of state, a record a line (ADR-012, standby.h)
static esp_err_t standby_get(httpd_req_t *req) {
    char value[16];
    const uint32_t from = query(req, "from", value, sizeof(value)) ? strtoul(value, NULL, 10) : 0;
    char *buf = heap_caps_malloc(RTT_CHUNK, MALLOC_CAP_SPIRAM);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    uint32_t next;
    const size_t n = standby_read(from, buf, RTT_CHUNK, &next);
    char at[16];
    snprintf(at, sizeof(at), "%lu", (unsigned long) next);
    httpd_resp_set_type(req, "application/x-ndjson; charset=utf-8");
    httpd_resp_set_hdr(req, "X-Standby-Next", at);
    const esp_err_t ret = httpd_resp_send(req, buf, n);
    free(buf);
    return ret;
}


// Stands in for her body lying face down (face_down=1) or lifted (0), as /touch for a finger: to test the screen's
// states without hands
static esp_err_t standby_post(httpd_req_t *req) {
    char value[8];
    if (!query(req, "face_down", value, sizeof(value))) {
        return reply(req, "400 Bad Request", "text/plain", "face_down=1 or 0\n");
    }
    standby_face_down(value[0] == '1');
    return reply(req, "200 OK", "text/plain", "ok\n");
}


// The processor allowed to slow when nothing needs it (slow=1, the default) or kept at full speed (slow=0)
static esp_err_t speed_post(httpd_req_t *req) {
    char value[8];
    if (!query(req, "slow", value, sizeof(value))) {
        return reply(req, "400 Bad Request", "text/plain", "slow=1 or 0\n");
    }
    speed_slow(value[0] == '1');
    return reply(req, "200 OK", "text/plain", "ok\n");
}


// Her wardrobe (ADR-013): what she wears and every item she has
static esp_err_t wardrobe_get(httpd_req_t *req) {
    char *buf = malloc(4096);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    face_view_wardrobe(buf, 4096);
    const esp_err_t ret = reply(req, "200 OK", "application/json", buf);
    free(buf);
    return ret;
}

// Put on an item of her wardrobe (item=<name>), or take off her accessory or makeup (item=none&kind=accessory|makeup)
static esp_err_t wear_post(httpd_req_t *req) {
    static const char *const KEYS[WEAR_KINDS] = {"wardrobe.outfit", "wardrobe.accessory", "wardrobe.makeup"};
    standby_show("the remote control dressed her");      // something to show: the screen lights (ADR-012)
    char item[32], kind_name[16], err[96], list[512];
    if (!query(req, "item", item, sizeof(item))) {
        return reply(req, "400 Bad Request", "text/plain",
                     "item=<name> (GET /wardrobe), or item=none&kind=accessory|makeup\n");
    }
    // Its kind by which list has it ("none": by kind=, an accessory if not given); put on by the settings' task, which
    // may read flash
    wear_kind_t kind = WEAR_ACCESSORY;
    if (!strcmp(item, "none")) {
        if (query(req, "kind", kind_name, sizeof(kind_name)) && !strcmp(kind_name, "makeup")) {
            kind = WEAR_MAKEUP;
        }
    } else {
        for (int k = 0; k < WEAR_KINDS; k++) {
            const int n = face_view_wardrobe_items((wear_kind_t) k, list, sizeof list);
            for (const char *o = list; n > 0 && *o; o += strlen(o) + 1) {
                if (!strcmp(o, item)) {
                    kind = (wear_kind_t) k;
                }
            }
        }
    }
    if (!settings_set_by(KEYS[kind], item, "the remote control", err, sizeof err)) {
        return reply(req, "400 Bad Request", "text/plain", err);
    }
    return reply(req, "200 OK", "text/plain", "ok\n");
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


static esp_err_t faces_get(httpd_req_t *req) {
    const char *text = face_pack_text("faces");
    if (text == NULL) {
        return reply(req, "404 Not Found", "text/plain", "her face pack lists no faces: bake it again (bake_board.py)\n");
    }
    return reply(req, "200 OK", "text/plain; charset=utf-8", text);
}


static esp_err_t her_get(httpd_req_t *req) {
    return reply(req, "200 OK", "text/plain", her_on() ? "on\n" : "off\n");
}


static esp_err_t her_post(httpd_req_t *req) {
    char on[4];
    if (!query(req, "on", on, sizeof(on))) {
        return reply(req, "400 Bad Request", "text/plain", "her?on=0|1\n");
    }
    her_set_on(on[0] != '0');
    return her_get(req);
}


static esp_err_t express_post(httpd_req_t *req) {
    standby_show("the remote control showed a face");      // something to show: the screen lights (ADR-012)
    char name[24];
    if (!query(req, "name", name, sizeof(name)) || !face_view_express(name)) {
        return reply(req, "400 Bad Request", "text/plain", "unknown expression\n");
    }
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t look_post(httpd_req_t *req) {
    standby_show("the remote control turned her eyes");      // something to show: the screen lights (ADR-012)
    char dir[16], ms[16];
    const uint32_t hold = query(req, "ms", ms, sizeof(ms)) ? strtoul(ms, NULL, 10) : 2000;
    if (!query(req, "dir", dir, sizeof(dir)) || !face_view_look(dir, hold)) {
        return reply(req, "400 Bad Request", "text/plain", "unknown direction\n");
    }
    return reply(req, "200 OK", "text/plain", "ok\n");
}


// A small body, whole, with its end; false if it is empty, too long or cut
static bool small_body(httpd_req_t *req, char *buf, size_t size) {
    if (req->content_len == 0 || req->content_len >= size) {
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


// Her questions (ADR-010): asked by another agent, listed, answered from a browser or another agent
static esp_err_t ask_post(httpd_req_t *req) {
    EXT_RAM_BSS_ATTR static char body[1024];     // the HTTP server's task only
    if (!small_body(req, body, sizeof body)) {
        return reply(req, "400 Bad Request", "text/plain", "a JSON body of up to 1 KB\n");
    }
    jarena_t a = {0};
    const jv_t *in = json_parse(&a, body, strlen(body));
    const char *answers[QUESTION_ANSWERS];
    int n = 0;
    const jv_t *list = in ? jget(in, "answers") : NULL;
    bool ok = in != NULL && (list == NULL || list->t == J_ARR);
    for (const jv_t *k = list ? list->kid : NULL; ok && k != NULL; k = k->next) {
        ok = k->t == J_STR && n < QUESTION_ANSWERS;
        if (ok) answers[n++] = k->s;
    }
    char err[160] = "the body is not {\"question\":\"...\",\"answers\":[up to 4 strings],\"default\":\"one of them\","
                    "\"seconds\":N}";
    const uint32_t id = ok ? questions_ask(jstr(jget(in, "question"), NULL), answers, n, jstr(jget(in, "default"), NULL),
                                           (int) jnum(jget(in, "seconds"), 0), err, sizeof err) : 0;
    jarena_free(&a);
    if (id == 0) {
        strlcat(err, "\n", sizeof err);
        return reply(req, "400 Bad Request", "text/plain", err);
    }
    char out[32];
    snprintf(out, sizeof out, "{\"id\":%lu}\n", (unsigned long) id);
    return reply(req, "200 OK", "application/json", out);
}


static esp_err_t questions_get(httpd_req_t *req) {
    EXT_RAM_BSS_ATTR static char out[3072];      // the HTTP server's task only
    questions_json(out, sizeof out);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return reply(req, "200 OK", "application/json", out);
}


static esp_err_t answer_post(httpd_req_t *req) {
    char id[12], via[12] = "";
    EXT_RAM_BSS_ATTR static char body[QUESTION_TEXT];
    if (!query(req, "id", id, sizeof id) || !small_body(req, body, sizeof body)) {
        return reply(req, "400 Bad Request", "text/plain", "answer?id=N, the answer in the body (1 to 199 bytes)\n");
    }
    query(req, "via", via, sizeof via);
    char err[128];
    if (!questions_answer((uint32_t) strtoul(id, NULL, 10), body,
                          !strcmp(via, "browser") ? "in a browser" : "over the network", err, sizeof err)) {
        strlcat(err, "\n", sizeof err);
        return reply(req, "409 Conflict", "text/plain", err);
    }
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t say_post(httpd_req_t *req) {
    standby_show("the remote control put words in the bubble");      // something to show: the screen lights (ADR-012)
    if (req->content_len == 0 || req->content_len > SAY_MAX) {
        return reply(req, "400 Bad Request", "text/plain", "say 1 to 2048 bytes\n");
    }
    char *text = malloc(req->content_len + 1);
    if (text == NULL) {
        return httpd_resp_send_500(req);
    }
    size_t got = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, text + got, req->content_len - got);
        if (n <= 0) {
            free(text);
            return ESP_FAIL;
        }
        got += n;
    }
    text[got] = '\0';
    face_view_say(text);
    free(text);
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t demo_post(httpd_req_t *req) {
    standby_show("the remote control started her demo");      // something to show: the screen lights (ADR-012)
    char on[4] = "1";
    query(req, "on", on, sizeof(on));
    face_view_demo(on[0] != '0');
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t rotate_post(httpd_req_t *req) {
    standby_show("the remote control turned the screen");      // something to show: the screen lights (ADR-012)
    char deg[8], on[4];
    if (query(req, "auto", on, sizeof(on))) {
        body_auto_rotate(on[0] != '0');
        return reply(req, "200 OK", "text/plain", "ok\n");
    }
    if (!query(req, "deg", deg, sizeof(deg)) || !face_view_rotate(atoi(deg))) {
        return reply(req, "400 Bad Request", "text/plain", "deg is 0, 90, 180 or 270; or auto=1\n");
    }
    body_auto_rotate(false);
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t body_get(httpd_req_t *req) {
    char buf[256];
    body_status(buf, sizeof(buf));
    return reply(req, "200 OK", "application/json", buf);
}


static esp_err_t imu_post(httpd_req_t *req) {
    char id[8] = "", us[12] = "0", specific[12] = "0", buf[160];
    if (!query(req, "id", id, sizeof(id))) {
        return reply(req, "400 Bad Request", "text/plain", "id is an SH-2 sensor id, in decimal\n");
    }
    query(req, "us", us, sizeof(us));
    query(req, "specific", specific, sizeof(specific));
    body_probe(atoi(id), (uint32_t) strtoul(us, NULL, 10), (uint32_t) strtoul(specific, NULL, 0), buf, sizeof(buf));
    return reply(req, "200 OK", "application/json", buf);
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
    char what[288], decoded[96];
    if (!query(req, "what", what, sizeof(what))) {
        return reply(req, "400 Bad Request", "text/plain", "what: the event in words, as \"you were ...\" goes on\n");
    }
    url_decode(what, decoded, sizeof(decoded));
    events_add("%s", decoded);
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t nudge_post(httpd_req_t *req) {
    standby_show("the remote control moved her hair");      // something to show: the screen lights (ADR-012)
    char x[12] = "0";
    query(req, "x", x, sizeof(x));
    face_view_nudge(strtof(x, NULL));
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t tear_free_post(httpd_req_t *req) {
    char on[4] = "1";
    query(req, "on", on, sizeof(on));
    display_flush_set_tear_free(on[0] != '0');
    return reply(req, "200 OK", "text/plain", "ok\n");
}


// A touch, as a finger would make it: from x, y on the screen as she is drawn, to to_x, to_y, ms long
static esp_err_t touch_post(httpd_req_t *req) {
    standby_show("someone touched it");      // something to show: the screen lights (ADR-012)
    char x[8], y[8], tx[8], ty[8], ms[8];
    if (!query(req, "x", x, sizeof(x)) || !query(req, "y", y, sizeof(y))) {
        return reply(req, "400 Bad Request", "text/plain", "touch?x=&y=[&to_x=&to_y=][&ms=]\n");
    }
    const bool to = query(req, "to_x", tx, sizeof(tx)) && query(req, "to_y", ty, sizeof(ty));
    if (!face_view_touch(atoi(x), atoi(y), to ? atoi(tx) : atoi(x), to ? atoi(ty) : atoi(y),
                         query(req, "ms", ms, sizeof(ms)) ? strtoul(ms, NULL, 10) : 100)) {
        return reply(req, "503 Service Unavailable", "text/plain", "no face\n");
    }
    return reply(req, "200 OK", "text/plain", "ok\n");
}


// Her clock, for recording her frame by frame: run=0 stops it, step=N moves it N ms on (drawing as it goes, every
// 10 ms, as the running clock would), run=1 lets it run again. A restart lets it run
static bool clock_stopped;

static esp_err_t clock_post(httpd_req_t *req) {
    standby_show("the remote control is recording her");      // something to show: the screen lights (ADR-012)
    char v[12];
    screen_read_lock(true);     // it stands in for the screen's clock: what it asks of her runs here, now
    if (query(req, "run", v, sizeof(v))) {
        char seed[12];
        const bool seeded = v[0] == '0' && query(req, "seed", seed, sizeof(seed));
        if (lvgl_port_lock(1000)) {
            if (v[0] == '0' && !clock_stopped) {
                lvgl_port_stop();
                clock_stopped = true;
            } else if (v[0] != '0' && clock_stopped) {
                lvgl_port_resume();
                clock_stopped = false;
            }
            face_view_fix(seeded ? strtoul(seed, NULL, 10) : 0);
            lvgl_port_unlock();
        }
    } else if (query(req, "step", v, sizeof(v)) && clock_stopped) {
        const uint32_t ms = strtoul(v, NULL, 10);
        if (lvgl_port_lock(1000)) {
            screen_run_waiting();       // what she was told before this step, at the step's start (as animate.py does)
            lv_timer_enable(true);
            for (uint32_t t = 0; t < ms; t += 10) {
                lv_tick_inc(10);
                lv_timer_handler();
            }
            lv_timer_enable(false);
            lvgl_port_unlock();
        }
    } else {
        screen_read_lock(false);
        return reply(req, "400 Bad Request", "text/plain", "clock?run=0|1, or clock?step=ms when stopped\n");
    }
    screen_read_lock(false);
    char buf[48];
    snprintf(buf, sizeof(buf), "{\"stopped\":%s,\"ms\":%lu}", clock_stopped ? "true" : "false",
             (unsigned long) lv_tick_get());
    return reply_json(req, buf);
}


static esp_err_t restart_post(httpd_req_t *req) {
    reply(req, "200 OK", "text/plain", "restarting\n");
    restart_soon();
    return ESP_OK;
}


typedef esp_err_t (*sink_t)(void *ctx, const void *data, size_t len);
static esp_err_t receive(httpd_req_t *req, sink_t write, void *ctx);


// Her agent harness: the chat page, her messages, the chat as it happens, the files of her storage

#define CHAT_MAX 2048
#define FILE_PUT_MAX (2 * 1024 * 1024)   // her longest transcript, with room

// A finger for the remote control, through LVGL's own touch input as a real one goes: a press at x, y (the screen as
// it is turned now) held ms, optionally moved to to_x, to_y (a swipe), so a page can be used as a person uses it
// It wakes the screen's task as the touch chip's interrupt does, every FINGER_REPORT_MS while down and once when
// lifted, so the probe times it as a real finger (lvgl_display.c)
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
    display_probe_touched(finger.indev);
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
    const int32_t pw = DISP_H_RES_PIXEL, ph = DISP_V_RES_PIXEL;
    lv_point_t p = l;
    switch (lv_display_get_rotation(lv_display_get_default())) {
        case LV_DISPLAY_ROTATION_90: p = (lv_point_t) {l.y, ph - 1 - l.x}; break;
        case LV_DISPLAY_ROTATION_180: p = (lv_point_t) {pw - 1 - l.x, ph - 1 - l.y}; break;
        case LV_DISPLAY_ROTATION_270: p = (lv_point_t) {pw - 1 - l.y, l.x}; break;
        default: break;
    }
    data->point = p;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static esp_err_t press_post(httpd_req_t *req) {
    standby_show("someone touched it");      // something to show: the screen lights (ADR-012)
    char x[8], y[8], tx[8], ty[8], ms[8];
    if (!query(req, "x", x, sizeof(x)) || !query(req, "y", y, sizeof(y))) {
        return reply(req, "400 Bad Request", "text/plain", "press?x=&y=[&to_x=&to_y=][&ms=]\n");
    }
    const bool to = query(req, "to_x", tx, sizeof(tx)) && query(req, "to_y", ty, sizeof(ty));
    const uint32_t hold = query(req, "ms", ms, sizeof(ms)) ? LV_CLAMP(20, strtoul(ms, NULL, 10), 5000) : 80;
    finger_t f = {.from = {atoi(x), atoi(y)}, .hold_ms = hold};
    f.to = to ? (lv_point_t) {atoi(tx), atoi(ty)} : f.from;
    if (!screen_run_wait(put_finger, &f, sizeof f, 1000)) {
        return reply(req, "503 Service Unavailable", "text/plain", "busy\n");
    }
    vTaskDelay(pdMS_TO_TICKS(hold + 120));            // answered once it is lifted
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static void put_finger(void *arg) {
    const finger_t *f = arg;
    if (finger.indev == NULL) {
        finger.indev = lv_indev_create();
        lv_indev_set_type(finger.indev, LV_INDEV_TYPE_POINTER);
        lv_indev_set_mode(finger.indev, LV_INDEV_MODE_EVENT);
        lv_indev_set_read_cb(finger.indev, finger_read);
        display_probe_indev(finger.indev);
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
    if (!query(req, "show", u.show, sizeof u.show)) {
        return reply(req, "400 Bad Request", "text/plain", "ui?show=menu|settings|face\n");
    }
    if (!query(req, "page", u.page, sizeof u.page)) {
        u.page[0] = '\0';
    }
    if (query(req, "row", row, sizeof row)) {
        u.row = (int8_t) atoi(row);
    }
    if (!screen_run_wait(ui_show, &u, sizeof u, 2000)) {
        return httpd_resp_send_500(req);
    }
    return u.ok ? reply(req, "200 OK", "text/plain", "ok\n") : reply(req, "404 Not Found", "text/plain", "no such page or row\n");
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
    const esp_err_t r = b.oom ? httpd_resp_send_500(req) : reply_json(req, b.p);
    buf_free(&b);
    return r;
}


static esp_err_t settings_post(httpd_req_t *req) {
    char key[32], value[160], err[120];
    if (!query(req, "key", key, sizeof key)) {
        return reply(req, "400 Bad Request", "text/plain", "settings?key=... with the value as the body\n");
    }
    if (req->content_len >= sizeof value) {
        return reply(req, "400 Bad Request", "text/plain", "a value of under 160 bytes\n");
    }
    size_t got = 0;
    while (got < req->content_len) {
        const int r = httpd_req_recv(req, value + got, req->content_len - got);
        if (r <= 0) {
            return httpd_resp_send_500(req);
        }
        got += r;
    }
    value[got] = '\0';
    if (!settings_set(key, value, err, sizeof err)) {
        return reply(req, "400 Bad Request", "text/plain", err);
    }
    ESP_LOGI(TAG, "Setting %s changed", key);
    return reply(req, "200 OK", "text/plain", "ok\n");
}


extern const char chat_page_start[] asm("_binary_chat_page_html_start");
extern const char chat_page_end[] asm("_binary_chat_page_html_end");

static esp_err_t chat_page_get(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, chat_page_start, chat_page_end - chat_page_start);
}


static esp_err_t chat_post(httpd_req_t *req) {
    if (req->content_len == 0 || req->content_len > CHAT_MAX) {
        return reply(req, "400 Bad Request", "text/plain", "a message of 1 to 2048 bytes\n");
    }
    char *text = malloc(req->content_len + 1);
    if (text == NULL) {
        return httpd_resp_send_500(req);
    }
    size_t got = 0;
    while (got < req->content_len) {
        int n = httpd_req_recv(req, text + got, req->content_len - got);
        if (n <= 0) {
            free(text);
            return ESP_FAIL;
        }
        got += n;
    }
    text[got] = '\0';
    const bool queued = her_send(text);
    free(text);
    return queued ? reply(req, "200 OK", "text/plain", "ok\n")
                  : reply(req, "503 Service Unavailable", "text/plain", "She has too many messages waiting\n");
}


static esp_err_t chat_log_get(httpd_req_t *req) {
    char from_s[16];
    const size_t from = query(req, "from", from_s, sizeof(from_s)) ? strtoul(from_s, NULL, 10) : 0;
    char *buf = malloc(CHUNK);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    size_t next;
    const size_t n = her_chat_read(from, buf, CHUNK, &next);
    char next_s[16];
    snprintf(next_s, sizeof(next_s), "%u", (unsigned) next);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "X-Chat-Next", next_s);
    httpd_resp_set_hdr(req, "X-Busy", her_busy() ? "1" : "0");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const esp_err_t ret = httpd_resp_send(req, buf, n);
    free(buf);
    return ret;
}


// A path under her storage: letters, digits, '-', '_', '.', '/'; no "..", not absolute
static bool her_path(httpd_req_t *req, char *full, size_t size) {
    char rel[96];
    if (!query(req, "path", rel, sizeof(rel)) || !rel[0] || rel[0] == '/' || strstr(rel, "..")) {
        return false;
    }
    for (const char *c = rel; *c; c++) {
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("-_./", *c))) {
            return false;
        }
    }
    snprintf(full, size, HER_ROOT "/%s", rel);
    return true;
}


// Every file of her storage, as JSON: [{"path":"settings.json","size":512},...], folders walked to a depth of 4
static size_t list_files(char *dir, size_t dir_len, char *out, size_t at, size_t size, int depth) {
    DIR *d = opendir(dir);
    if (d == NULL) {
        return at;
    }
    struct dirent *e;
    while ((e = readdir(d)) != NULL && at < size - 160) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || dir_len + 2 + strlen(e->d_name) >= 160) {
            continue;
        }
        snprintf(dir + dir_len, 160 - dir_len, "/%s", e->d_name);
        struct stat st;
        if (stat(dir, &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                if (depth < 4) {
                    at = list_files(dir, strlen(dir), out, at, size, depth + 1);
                }
            } else {
                at += snprintf(out + at, size - at, "%s{\"path\":\"%s\",\"size\":%ld}", at > 1 ? "," : "",
                               dir + sizeof(HER_ROOT), (long) st.st_size);
            }
        }
        dir[dir_len] = '\0';
    }
    closedir(d);
    return at;
}

static esp_err_t files_get(httpd_req_t *req) {
    const size_t size = 32 * 1024;
    char *out = malloc(size);
    char dir[160] = HER_ROOT;
    if (out == NULL) {
        return httpd_resp_send_500(req);
    }
    out[0] = '[';
    size_t at = list_files(dir, strlen(dir), out, 1, size, 0);
    snprintf(out + at, size - at, "]");
    const esp_err_t ret = reply_json(req, out);
    free(out);
    return ret;
}


static esp_err_t file_get(httpd_req_t *req) {
    char path[128];
    if (!her_path(req, path, sizeof(path))) {
        return reply(req, "400 Bad Request", "text/plain", "path=a file under her storage, e.g. settings.json\n");
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return reply(req, "404 Not Found", "text/plain", "no such file\n");
    }
    char *buf = malloc(CHUNK);
    if (buf == NULL) {
        fclose(f);
        return httpd_resp_send_500(req);
    }
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    esp_err_t ret = ESP_OK;
    size_t n;
    while (ret == ESP_OK && (n = fread(buf, 1, CHUNK, f)) > 0) {
        ret = httpd_resp_send_chunk(req, buf, n);
    }
    fclose(f);
    free(buf);
    return ret == ESP_OK ? httpd_resp_send_chunk(req, NULL, 0) : ret;
}


static esp_err_t file_sink(void *ctx, const void *data, size_t len) {
    return fwrite(data, 1, len, (FILE *) ctx) == len ? ESP_OK : ESP_FAIL;
}


static esp_err_t file_delete(httpd_req_t *req) {
    char path[128];
    if (!her_path(req, path, sizeof(path))) {
        return reply(req, "400 Bad Request", "text/plain", "path=a file under her storage\n");
    }
    plat_writing(true);     // a restart waits for it (ADR-010)
    const bool ok = unlink(path) == 0;
    plat_writing(false);
    if (!ok) {
        return reply(req, "404 Not Found", "text/plain", "no such file\n");
    }
    ESP_LOGI(TAG, "File deleted: %s", path);
    return reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t file_put(httpd_req_t *req) {
    char path[128], tmp[136];
    if (!her_path(req, path, sizeof(path)) || req->content_len > FILE_PUT_MAX) {
        return reply(req, "400 Bad Request", "text/plain", "path=a file under her storage, up to 2 MB\n");
    }
    for (char *slash = strchr(path + sizeof(HER_ROOT), '/'); slash != NULL; slash = strchr(slash + 1, '/')) {
        *slash = '\0';     // its folders, made as needed
        mkdir(path, 0777);
        *slash = '/';
    }
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        return reply(req, "500 Internal Server Error", "text/plain", "can't write there (is her storage mounted?)\n");
    }
    esp_err_t ret = receive(req, file_sink, f);
    fclose(f);
    if (ret == ESP_OK) {
        plat_writing(true);     // a restart waits for it (ADR-010); LittleFS replaces the file in one step
        ret = plat_rename(tmp, path) ? ESP_OK : ESP_FAIL;
        plat_writing(false);
    }
    if (ret != ESP_OK) {
        remove(tmp);
        return reply(req, "500 Internal Server Error", "text/plain", "the upload failed\n");
    }
    ESP_LOGI(TAG, "File written: %s (%u bytes)", path, (unsigned) req->content_len);
    return reply(req, "200 OK", "text/plain", "ok\n");
}


// Receive the body in chunks and hand each to `write`

static esp_err_t receive(httpd_req_t *req, sink_t write, void *ctx) {
    char *buf = malloc(CHUNK);
    if (buf == NULL) {
        return ESP_ERR_NO_MEM;
    }
    size_t left = req->content_len;
    esp_err_t ret = ESP_OK;
    int waits = 0;
    while (left > 0 && ret == ESP_OK) {
        int n = httpd_req_recv(req, buf, left < CHUNK ? left : CHUNK);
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



static volatile int64_t uploading_until_us;   // an upload's last piece came under 5 s ago

bool remote_http_uploading(void) {
    return esp_timer_get_time() < uploading_until_us;
}

static void upload_progress(size_t bytes, size_t total) {
    uploading_until_us = esp_timer_get_time() + 5000000;
    if (bytes / (256 * 1024) != (bytes - CHUNK) / (256 * 1024)) {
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
    upload_progress(w->at, w->total);
    return ret;
}


static esp_err_t ota_post(httpd_req_t *req) {
    standby_show("a firmware upload began");      // something to show: the screen lights (ADR-012)
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (part == NULL || req->content_len == 0 || req->content_len > part->size) {
        return reply(req, "400 Bad Request", "text/plain", "no room for this firmware\n");
    }
    ESP_LOGI(TAG, "Firmware upload: %u bytes into %s", (unsigned) req->content_len, part->label);
    ota_write_t ota = {.total = req->content_len};
    upload_progress(0, req->content_len);
    esp_err_t ret = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &ota.handle);
    if (ret == ESP_OK) {
        ret = receive(req, ota_sink, &ota);
        ESP_LOGI(TAG, "Firmware received, checking it");
        esp_err_t end = esp_ota_end(ota.handle);
        ret = ret == ESP_OK ? end : ret;
    }
    if (ret == ESP_OK) {
        ret = esp_ota_set_boot_partition(part);
    }
    if (ret == ESP_ERR_OTA_ROLLBACK_INVALID_STATE) {
        return reply(req, "409 Conflict", "text/plain",
                     "the firmware running is still showing it works (up to 90 s after it starts): send it again then\n");
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Firmware upload failed: %s", esp_err_to_name(ret));
        return reply(req, "500 Internal Server Error", "text/plain", esp_err_to_name(ret));
    }
    ESP_LOGI(TAG, "Firmware written, restarting into it");
    reply(req, "200 OK", "text/plain", "ok, restarting\n");
    restart_soon();
    return ESP_OK;
}


typedef struct {
    const esp_partition_t *part;
    size_t at, total;
} face_write_t;

static esp_err_t face_sink(void *ctx, const void *data, size_t len) {
    face_write_t *w = ctx;
    esp_err_t ret = esp_partition_write(w->part, w->at, data, len);
    w->at += len;
    upload_progress(w->at, w->total);
    return ret;
}


static esp_err_t face_post(httpd_req_t *req) {
    standby_show("a face upload began");      // something to show: the screen lights (ADR-012)
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "face");
    if (part == NULL || req->content_len < 16 || req->content_len > part->size) {
        return reply(req, "400 Bad Request", "text/plain", "no room for this face\n");
    }
    ESP_LOGI(TAG, "Face upload: %u bytes", (unsigned) req->content_len);
    // The screen draws from the partition: take the face off it before the partition changes
    face_view_stop("Updating her face...");
    const size_t erase = (req->content_len + part->erase_size - 1) / part->erase_size * part->erase_size;
    esp_err_t ret = esp_partition_erase_range(part, 0, erase);
    face_write_t w = {.part = part, .at = 0, .total = req->content_len};
    upload_progress(0, req->content_len);
    if (ret == ESP_OK) {
        ret = receive(req, face_sink, &w);
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Face upload failed: %s", esp_err_to_name(ret));
        reply(req, "500 Internal Server Error", "text/plain", esp_err_to_name(ret));
    } else {
        ESP_LOGI(TAG, "Face written, restarting");
        reply(req, "200 OK", "text/plain", "ok, restarting\n");
    }
    restart_soon();
    return ESP_OK;
}


static httpd_handle_t server = NULL;

bool remote_http_running(void) {
    return server != NULL;
}

void *remote_http_server(void) {
    return &server;
}


// Each request holds the processor at full speed while it is answered (ADR-012): every handler runs through this one,
// the handler itself in user_ctx. Not the connections: a client may leave one open long after its last request
static esp_err_t answered_fast(httpd_req_t *req) {
    esp_err_t (*handler)(httpd_req_t *) = req->user_ctx;
    speed_hold(SPEED_WEB, true);
    const esp_err_t ret = handler(req);
    speed_hold(SPEED_WEB, false);
    return ret;
}


esp_err_t remote_http_start(void) {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = REMOTE_HTTP_PORT;
    cfg.stack_size = REMOTE_HTTP_STACK;
    cfg.task_priority = PRIO_REMOTE;
    cfg.max_uri_handlers = 64;   // ours, and the Wi-Fi set-up's while it runs
    cfg.recv_wait_timeout = 10;
    cfg.send_wait_timeout = 10;
    cfg.lru_purge_enable = true;
    ESP_RETURN_ON_ERROR(httpd_start(&server, &cfg), TAG, "start");
    speed_hold(SPEED_WEB, false);    // speed_start held it until the server counts its own connections

    const httpd_uri_t uris[] = {
        {.uri = "/", .method = HTTP_GET, .handler = help_get},
        {.uri = "/status", .method = HTTP_GET, .handler = status_get},
        {.uri = "/stats", .method = HTTP_GET, .handler = stats_get},
        {.uri = "/tasks", .method = HTTP_GET, .handler = tasks_get},
        {.uri = "/log", .method = HTTP_GET, .handler = log_get},
        {.uri = "/events", .method = HTTP_GET, .handler = events_get},
        {.uri = "/rtt", .method = HTTP_GET, .handler = rtt_get},
        {.uri = "/standby", .method = HTTP_GET, .handler = standby_get},
        {.uri = "/standby", .method = HTTP_POST, .handler = standby_post},
        {.uri = "/pm", .method = HTTP_GET, .handler = pm_get},
        {.uri = "/wardrobe", .method = HTTP_GET, .handler = wardrobe_get},
        {.uri = "/wear", .method = HTTP_POST, .handler = wear_post},
        {.uri = "/speed", .method = HTTP_POST, .handler = speed_post},
        {.uri = "/ask", .method = HTTP_POST, .handler = ask_post},
        {.uri = "/questions", .method = HTTP_GET, .handler = questions_get},
        {.uri = "/answer", .method = HTTP_POST, .handler = answer_post},
        {.uri = "/her", .method = HTTP_GET, .handler = her_get},
        {.uri = "/faces", .method = HTTP_GET, .handler = faces_get},
        {.uri = "/her", .method = HTTP_POST, .handler = her_post},
        {.uri = "/screen", .method = HTTP_GET, .handler = screen_get},
        {.uri = "/express", .method = HTTP_POST, .handler = express_post},
        {.uri = "/look", .method = HTTP_POST, .handler = look_post},
        {.uri = "/say", .method = HTTP_POST, .handler = say_post},
        {.uri = "/demo", .method = HTTP_POST, .handler = demo_post},
        {.uri = "/rotate", .method = HTTP_POST, .handler = rotate_post},
        {.uri = "/body", .method = HTTP_GET, .handler = body_get},
        {.uri = "/nudge", .method = HTTP_POST, .handler = nudge_post},
        {.uri = "/imu", .method = HTTP_POST, .handler = imu_post},
        {.uri = "/event", .method = HTTP_POST, .handler = event_post},
        {.uri = "/tear_free", .method = HTTP_POST, .handler = tear_free_post},
        {.uri = "/touch", .method = HTTP_POST, .handler = touch_post},
        {.uri = "/clock", .method = HTTP_POST, .handler = clock_post},
        {.uri = "/restart", .method = HTTP_POST, .handler = restart_post},
        {.uri = "/ota", .method = HTTP_POST, .handler = ota_post},
        {.uri = "/face", .method = HTTP_POST, .handler = face_post},
        {.uri = "/ui", .method = HTTP_POST, .handler = ui_post},
        {.uri = "/press", .method = HTTP_POST, .handler = press_post},
        {.uri = "/settings", .method = HTTP_GET, .handler = settings_page_get},
        {.uri = "/settings/list", .method = HTTP_GET, .handler = settings_list_get},
        {.uri = "/settings", .method = HTTP_POST, .handler = settings_post},
        {.uri = "/chat", .method = HTTP_GET, .handler = chat_page_get},
        {.uri = "/chat", .method = HTTP_POST, .handler = chat_post},
        {.uri = "/chat/log", .method = HTTP_GET, .handler = chat_log_get},
        {.uri = "/file", .method = HTTP_GET, .handler = file_get},
        {.uri = "/files", .method = HTTP_GET, .handler = files_get},
        {.uri = "/file", .method = HTTP_PUT, .handler = file_put},
        {.uri = "/file", .method = HTTP_DELETE, .handler = file_delete},
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_uri_t u = uris[i];
        u.user_ctx = (void *) u.handler;
        u.handler = answered_fast;
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &u), TAG, "%s", uris[i].uri);
    }
    ESP_LOGI(TAG, "Remote control on port %d", REMOTE_HTTP_PORT);
    return ESP_OK;
}
