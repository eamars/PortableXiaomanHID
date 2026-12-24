#include "her_web.h"

#include <stdlib.h>
#include <string.h>

#include "esp_lvgl_port.h"
#include "events.h"
#include "face_pack.h"
#include "her_face.h"
#include "lvgl.h"
#include "screen.h"
#include "web.h"

static esp_err_t events_get(httpd_req_t *req) {
    return web_lines_get(req, events_read, WEB_CHUNK, "text/plain; charset=utf-8", "X-Events-Next");
}


// Her wardrobe (ADR-013): what she wears and every item she has
static esp_err_t wardrobe_get(httpd_req_t *req) {
    char *buf = malloc(4096);
    if (buf == NULL) {
        return httpd_resp_send_500(req);
    }
    her_face_wardrobe(buf, 4096);
    const esp_err_t ret = web_reply(req, "200 OK", "application/json", buf);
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


static esp_err_t express_post(httpd_req_t *req) {
    web_seen("the remote control showed a face");      // something to show: the screen lights (ADR-012)
    char name[24];
    if (!web_query(req, "name", name, sizeof(name)) || !her_face_express(name)) {
        return web_reply(req, "400 Bad Request", "text/plain", "unknown expression\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t look_post(httpd_req_t *req) {
    web_seen("the remote control turned her eyes");      // something to show: the screen lights (ADR-012)
    char dir[16], ms[16];
    const uint32_t hold = web_query(req, "ms", ms, sizeof(ms)) ? strtoul(ms, NULL, 10) : 2000;
    if (!web_query(req, "dir", dir, sizeof(dir)) || !her_face_look(dir, hold)) {
        return web_reply(req, "400 Bad Request", "text/plain", "unknown direction\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t nudge_post(httpd_req_t *req) {
    web_seen("the remote control moved her hair");      // something to show: the screen lights (ADR-012)
    char x[12] = "0";
    web_query(req, "x", x, sizeof(x));
    her_face_nudge(strtof(x, NULL));
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


// Her clock, for recording her frame by frame: run=0 stops it, step=N moves it N ms on (drawing as it goes, every
// 10 ms, as the running clock would), run=1 lets it run again. A restart lets it run
static bool clock_stopped;

static esp_err_t clock_post(httpd_req_t *req) {
    web_seen("the remote control is recording her");      // something to show: the screen lights (ADR-012)
    char v[12];
    screen_read_lock(true);     // it stands in for the screen's clock: what it asks of her runs here, now
    if (web_query(req, "run", v, sizeof(v))) {
        char seed[12];
        const bool seeded = v[0] == '0' && web_query(req, "seed", seed, sizeof(seed));
        if (lvgl_port_lock(1000)) {
            if (v[0] == '0' && !clock_stopped) {
                lvgl_port_stop();
                screen_watch_pause(true);
                clock_stopped = true;
            } else if (v[0] != '0' && clock_stopped) {
                lvgl_port_resume();
                screen_watch_pause(false);
                clock_stopped = false;
            }
            her_face_fix(seeded ? strtoul(seed, NULL, 10) : 0);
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


static const char HELP[] =
    "GET  /events?from=N             what happened to her from position N, in words, a line each \"HH:MM:SS what\"\n"
    "                                (header X-Events-Next: where the next read starts): touches, knocks, pickups...\n"
    "GET  /wardrobe                  her wardrobe (ADR-013): what she wears, and each outfit, accessory and makeup\n"
    "GET  /faces                     what her face can show: lines \"face<TAB>name<TAB>what it shows\", then\n"
    "                                \"look<TAB>name\" (from her face pack)\n"
    "POST /express?name=smile        one of her faces (GET /faces)\n"
    "POST /look?dir=left&ms=2000     left right up down centre\n"
    "POST /clock?run=0               stop her clock (run=1 runs it); step=50 moves it 50 ms on, to record frames;\n"
    "                                run=0&seed=N also puts her at rest with fixed random choices (tools/face_bake/animate.py)\n"
    "POST /nudge?x=150               push her bangs across (px/s), to see them swing\n";


esp_err_t her_web_start(void) {
    static const httpd_uri_t URIS[] = {
        {.uri = "/events", .method = HTTP_GET, .handler = events_get},
        {.uri = "/wardrobe", .method = HTTP_GET, .handler = wardrobe_get},
        {.uri = "/faces", .method = HTTP_GET, .handler = faces_get},
        {.uri = "/express", .method = HTTP_POST, .handler = express_post},
        {.uri = "/look", .method = HTTP_POST, .handler = look_post},
        {.uri = "/nudge", .method = HTTP_POST, .handler = nudge_post},
        {.uri = "/clock", .method = HTTP_POST, .handler = clock_post},
    };
    return web_add(URIS, sizeof URIS / sizeof URIS[0], HELP);
}
