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
#include "questions.h"
#include "face_pack.h"
#include "events.h"
#include "body.h"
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
    "                                ms= how long the finger stayed (700 or more, without moving: a hold). On a\n"
    "                                dark screen, as a finger there, it only lights the screen\n"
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
    "                                input (a press, a hold, a swipe): pages used as a person uses them. On a\n"
    "                                dark screen, as a finger there, it only lights the screen\n"
    "POST /ui?show=menu              what is over her face, to look at it (GET /screen): menu (the power button's),\n"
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
    return web_reply_json(req, buf);
}


#define LINES_JSON "application/x-ndjson; charset=utf-8"
#define RECORDS_CHUNK (24 * 1024)

static esp_err_t events_get(httpd_req_t *req) {
    return web_lines_get(req, events_read, WEB_CHUNK, "text/plain; charset=utf-8", "X-Events-Next");
}

// Her round trip, a record a line (ADR-012, rtt.h)
static esp_err_t rtt_get(httpd_req_t *req) {
    return web_lines_get(req, rtt_read, RECORDS_CHUNK, LINES_JSON, "X-Rtt-Next");
}

// The screen's changes of state, a record a line (ADR-012, standby.h)
static esp_err_t standby_get(httpd_req_t *req) {
    return web_lines_get(req, standby_read, RECORDS_CHUNK, LINES_JSON, "X-Standby-Next");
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


// Her wardrobe (ADR-013): what she wears and every item she has
static esp_err_t wardrobe_get(httpd_req_t *req) {
    char *buf = malloc(4096);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    face_view_wardrobe(buf, 4096);
    const esp_err_t ret = web_reply(req, "200 OK", "application/json", buf);
    free(buf);
    return ret;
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
            const int n = face_view_wardrobe_items((wear_kind_t) k, list, sizeof list);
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


static esp_err_t faces_get(httpd_req_t *req) {
    const char *text = face_pack_text("faces");
    if (text == NULL) {
        return web_reply(req, "404 Not Found", "text/plain", "her face pack lists no faces: bake it again (bake_board.py)\n");
    }
    return web_reply(req, "200 OK", "text/plain; charset=utf-8", text);
}


static esp_err_t her_get(httpd_req_t *req) {
    return web_reply(req, "200 OK", "text/plain", her_on() ? "on\n" : "off\n");
}


static esp_err_t her_post(httpd_req_t *req) {
    char on[4];
    if (!web_query(req, "on", on, sizeof(on))) {
        return web_reply(req, "400 Bad Request", "text/plain", "her?on=0|1\n");
    }
    her_set_on(on[0] != '0');
    return her_get(req);
}


static esp_err_t express_post(httpd_req_t *req) {
    standby_show("the remote control showed a face");      // something to show: the screen lights (ADR-012)
    char name[24];
    if (!web_query(req, "name", name, sizeof(name)) || !face_view_express(name)) {
        return web_reply(req, "400 Bad Request", "text/plain", "unknown expression\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t look_post(httpd_req_t *req) {
    standby_show("the remote control turned her eyes");      // something to show: the screen lights (ADR-012)
    char dir[16], ms[16];
    const uint32_t hold = web_query(req, "ms", ms, sizeof(ms)) ? strtoul(ms, NULL, 10) : 2000;
    if (!web_query(req, "dir", dir, sizeof(dir)) || !face_view_look(dir, hold)) {
        return web_reply(req, "400 Bad Request", "text/plain", "unknown direction\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


// Her questions (ADR-010): asked by another agent, listed, answered from a browser or another agent
static esp_err_t ask_post(httpd_req_t *req) {
    EXT_RAM_BSS_ATTR static char body[1024];     // the HTTP server's task only
    if (!web_small_body(req, body, sizeof body)) {
        return web_reply(req, "400 Bad Request", "text/plain", "a JSON body of up to 1 KB\n");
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
        return web_reply(req, "400 Bad Request", "text/plain", err);
    }
    char out[32];
    snprintf(out, sizeof out, "{\"id\":%lu}\n", (unsigned long) id);
    return web_reply(req, "200 OK", "application/json", out);
}


static esp_err_t questions_get(httpd_req_t *req) {
    EXT_RAM_BSS_ATTR static char out[3072];      // the HTTP server's task only
    questions_json(out, sizeof out);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return web_reply(req, "200 OK", "application/json", out);
}


static esp_err_t answer_post(httpd_req_t *req) {
    char id[12], via[12] = "";
    EXT_RAM_BSS_ATTR static char body[QUESTION_TEXT];
    if (!web_query(req, "id", id, sizeof id) || !web_small_body(req, body, sizeof body)) {
        return web_reply(req, "400 Bad Request", "text/plain", "answer?id=N, the answer in the body (1 to 199 bytes)\n");
    }
    web_query(req, "via", via, sizeof via);
    char err[128];
    if (!questions_answer((uint32_t) strtoul(id, NULL, 10), body,
                          !strcmp(via, "browser") ? "in a browser" : "over the network", err, sizeof err)) {
        strlcat(err, "\n", sizeof err);
        return web_reply(req, "409 Conflict", "text/plain", err);
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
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


static esp_err_t nudge_post(httpd_req_t *req) {
    standby_show("the remote control moved her hair");      // something to show: the screen lights (ADR-012)
    char x[12] = "0";
    web_query(req, "x", x, sizeof(x));
    face_view_nudge(strtof(x, NULL));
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


// Her clock, for recording her frame by frame: run=0 stops it, step=N moves it N ms on (drawing as it goes, every
// 10 ms, as the running clock would), run=1 lets it run again. A restart lets it run
static bool clock_stopped;

static esp_err_t clock_post(httpd_req_t *req) {
    standby_show("the remote control is recording her");      // something to show: the screen lights (ADR-012)
    char v[12];
    screen_read_lock(true);     // it stands in for the screen's clock: what it asks of her runs here, now
    if (web_query(req, "run", v, sizeof(v))) {
        char seed[12];
        const bool seeded = v[0] == '0' && web_query(req, "seed", seed, sizeof(seed));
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
    } else if (web_query(req, "step", v, sizeof(v)) && clock_stopped) {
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
        return web_reply(req, "400 Bad Request", "text/plain", "clock?run=0|1, or clock?step=ms when stopped\n");
    }
    screen_read_lock(false);
    char buf[48];
    snprintf(buf, sizeof(buf), "{\"stopped\":%s,\"ms\":%lu}", clock_stopped ? "true" : "false",
             (unsigned long) lv_tick_get());
    return web_reply_json(req, buf);
}


// Her agent harness: the chat page, her messages, the chat as it happens, the files of her storage

#define CHAT_MAX 2048
#define FILE_PUT_MAX (2 * 1024 * 1024)   // her longest transcript, with room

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


extern const char chat_page_start[] asm("_binary_chat_page_html_start");
extern const char chat_page_end[] asm("_binary_chat_page_html_end");

static esp_err_t chat_page_get(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, chat_page_start, chat_page_end - chat_page_start);
}


static esp_err_t chat_post(httpd_req_t *req) {
    char *text = web_message_body(req, CHAT_MAX, "a message of 1 to 2048 bytes\n");
    if (text == NULL) {
        return ESP_OK;
    }
    const bool queued = her_send(text);
    free(text);
    return queued ? web_reply(req, "200 OK", "text/plain", "ok\n")
                  : web_reply(req, "503 Service Unavailable", "text/plain", "She has too many messages waiting\n");
}


static esp_err_t chat_log_get(httpd_req_t *req) {
    char from_s[16];
    const size_t from = web_query(req, "from", from_s, sizeof(from_s)) ? strtoul(from_s, NULL, 10) : 0;
    char *buf = malloc(WEB_CHUNK);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    size_t next;
    const size_t n = her_chat_read(from, buf, WEB_CHUNK, &next);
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
    if (!web_query(req, "path", rel, sizeof(rel)) || !rel[0] || rel[0] == '/' || strstr(rel, "..")) {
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
    const esp_err_t ret = web_reply_json(req, out);
    free(out);
    return ret;
}


static esp_err_t file_get(httpd_req_t *req) {
    char path[128];
    if (!her_path(req, path, sizeof(path))) {
        return web_reply(req, "400 Bad Request", "text/plain", "path=a file under her storage, e.g. settings.json\n");
    }
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        return web_reply(req, "404 Not Found", "text/plain", "no such file\n");
    }
    char *buf = malloc(WEB_CHUNK);
    if (buf == NULL) {
        fclose(f);
        return httpd_resp_send_500(req);
    }
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    esp_err_t ret = ESP_OK;
    size_t n;
    while (ret == ESP_OK && (n = fread(buf, 1, WEB_CHUNK, f)) > 0) {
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
        return web_reply(req, "400 Bad Request", "text/plain", "path=a file under her storage\n");
    }
    plat_writing(true);     // a restart waits for it (ADR-010)
    const bool ok = unlink(path) == 0;
    plat_writing(false);
    if (!ok) {
        return web_reply(req, "404 Not Found", "text/plain", "no such file\n");
    }
    ESP_LOGI(TAG, "File deleted: %s", path);
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t file_put(httpd_req_t *req) {
    char path[128], tmp[136];
    if (!her_path(req, path, sizeof(path)) || req->content_len > FILE_PUT_MAX) {
        return web_reply(req, "400 Bad Request", "text/plain", "path=a file under her storage, up to 2 MB\n");
    }
    for (char *slash = strchr(path + sizeof(HER_ROOT), '/'); slash != NULL; slash = strchr(slash + 1, '/')) {
        *slash = '\0';     // its folders, made as needed
        mkdir(path, 0777);
        *slash = '/';
    }
    snprintf(tmp, sizeof(tmp), "%s.new", path);
    FILE *f = fopen(tmp, "wb");
    if (f == NULL) {
        return web_reply(req, "500 Internal Server Error", "text/plain", "can't write there (is her storage mounted?)\n");
    }
    esp_err_t ret = web_receive(req, file_sink, f);
    fclose(f);
    if (ret == ESP_OK) {
        plat_writing(true);     // a restart waits for it (ADR-010); LittleFS replaces the file in one step
        ret = plat_rename(tmp, path) ? ESP_OK : ESP_FAIL;
        plat_writing(false);
    }
    if (ret != ESP_OK) {
        remove(tmp);
        return web_reply(req, "500 Internal Server Error", "text/plain", "the upload failed\n");
    }
    ESP_LOGI(TAG, "File written: %s (%u bytes)", path, (unsigned) req->content_len);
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
        {.uri = "/face", .method = HTTP_POST, .handler = face_post},
        {.uri = "/ui", .method = HTTP_POST, .handler = ui_post},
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
    static const web_device_t DEVICE = {
        .name = "face", .help = HELP, .uris = URIS, .uri_count = sizeof URIS / sizeof URIS[0], .status = status_own,
        .busy = busy, .seen = standby_show, .finger_made = display_probe_indev, .finger_moved = display_probe_touched,
    };
    ESP_RETURN_ON_ERROR(web_start(&DEVICE), TAG, "start");
    speed_hold(SPEED_WEB, false);    // speed_start held it until the server says itself when it is busy
    return ESP_OK;
}
