#include "remote.h"

#include <stdio.h>
#include <string.h>

#include "card.h"
#include "display_stats.h"
#include "firmware.h"
#include "girl.h"
#include "her_face.h"
#include "her_web.h"
#include "keyboard.h"
#include "loader.h"
#include "radio.h"
#include "web.h"

#define TYPE_MAX 256

static const char HELP[] =
    "XiaomanHID remote control, on the Tab5\n"
    "GET  /status                    the firmware, Wi-Fi, memory, the card, the keyboard and her state\n"
    "GET  /stats                     what the display did since the previous /stats (refreshes, time, pixels)\n"
    "GET  /tasks?ms=2000             every task over a window: its share of both cores, priority, core, stack left\n"
    "GET  /log?from=N                the log from position N (header X-Log-Next: where the next read starts)\n"
    "GET  /screen                    what the screen shows, as LVGL draws it (BMP)\n"
    "GET  /events?from=N             what happened to her from position N, in words, a line each \"HH:MM:SS what\"\n"
    "                                (header X-Events-Next: where the next read starts)\n"
    "GET  /faces                     what her face can show: lines \"face<TAB>name<TAB>what it shows\", then\n"
    "                                \"look<TAB>name\" (from her face pack)\n"
    "POST /express?name=smile        one of her faces (GET /faces)\n"
    "POST /look?dir=left&ms=2000     left right up down centre\n"
    "GET  /wardrobe                  her wardrobe: what she wears, and each outfit, accessory and makeup\n"
    "POST /nudge?x=150               push her bangs across (px/s), to see them swing\n"
    "POST /clock?run=0               stop her clock (run=1 runs it); step=50 moves it 50 ms on, to record frames;\n"
    "                                run=0&seed=N also puts her at rest with fixed random choices\n"
    "POST /face                      the body is a girl's face (tools/face_bake/board/tab5/<name>.bin), which goes on the\n"
    "                                card and makes her the girl here; restarts\n"
    "POST /scene?name=<girl>         the body is the picture behind her (board/tab5/scenes/<name>.bin), on the card\n"
    "POST /press?x=&y=[&to_x=&to_y=][&ms=80]  a finger on the screen (a press, a hold, a swipe)\n"
    "POST /type                      the body's characters (ASCII), as if typed on the keyboard\n"
    "POST /ota                       the body is a new firmware (devices/tab5/build/XiaomanTab5.bin); restarts into it\n"
    "POST /restart\n"
    "POST /applications              restarts into the Tab5's list of applications, as its button does\n";


static esp_err_t type_post(httpd_req_t *req) {
    char text[TYPE_MAX];
    if (!web_small_body(req, text, sizeof text)) {
        return web_reply(req, "400 Bad Request", "text/plain", "1 to 255 characters\n");
    }
    for (const char *c = text; *c; c++) {
        keyboard_type(*c == '\r' ? '\n' : (uint8_t) *c);
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static esp_err_t applications_post(httpd_req_t *req) {
    web_reply(req, "200 OK", "text/plain", "restarting into the list of applications\n");
    loader_ask();
    firmware_restart_soon();
    return ESP_OK;
}


static esp_err_t stats_get(httpd_req_t *req) {
    char buf[1024] = "{";
    const size_t n = display_stats_describe(buf + 1, sizeof buf - 2);
    strcpy(buf + 1 + n, "}");
    return web_reply_json(req, buf);
}


static void status_own(char *out, size_t size) {
    static const char *const CARD[] = {[CARD_NONE] = "none", [CARD_NOT_HERS] = "no xiaoman folder", [CARD_READY] = "ready"};
    char keys[192], her[320];
    keyboard_status(keys, sizeof keys);
    const bool here = her_face_status(her, sizeof her);
    snprintf(out, size, "\"card\":\"%s\",\"radio\":\"%s\",\"keyboard\":%s,\"her\":{\"face\":%s,\"girl\":\"%s\"%s%s}", CARD[card_state()],
             radio_state(), keys, here ? "true" : "false", girl_name(), here ? "," : "", here ? her : "");
}


esp_err_t remote_start(void) {
    static const httpd_uri_t URIS[] = {
        {.uri = "/type", .method = HTTP_POST, .handler = type_post},
        {.uri = "/applications", .method = HTTP_POST, .handler = applications_post},
        {.uri = "/stats", .method = HTTP_GET, .handler = stats_get},
        {.uri = "/face", .method = HTTP_POST, .handler = girl_face_post},
        {.uri = "/scene", .method = HTTP_POST, .handler = girl_scene_post},
    };
    static const web_device_t DEVICE = {
        .name = "tab5", .help = HELP, .uris = URIS, .uri_count = sizeof URIS / sizeof URIS[0], .status = status_own,
    };
    const esp_err_t ret = web_start(&DEVICE);
    return ret == ESP_OK ? her_web_start() : ret;
}
