#include "remote.h"

#include <stdio.h>
#include <string.h>

#include "card.h"
#include "firmware.h"
#include "keyboard.h"
#include "loader.h"
#include "radio.h"
#include "web.h"

#define TYPE_MAX 256

static const char HELP[] =
    "XiaomanHID remote control, on the Tab5\n"
    "GET  /status                    the firmware, Wi-Fi, memory, the card and the keyboard\n"
    "GET  /tasks?ms=2000             every task over a window: its share of both cores, priority, core, stack left\n"
    "GET  /log?from=N                the log from position N (header X-Log-Next: where the next read starts)\n"
    "GET  /screen                    what the screen shows, as LVGL draws it (BMP)\n"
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


static void status_own(char *out, size_t size) {
    static const char *const CARD[] = {[CARD_NONE] = "none", [CARD_NOT_HERS] = "no xiaoman folder", [CARD_READY] = "ready"};
    char keys[192];
    keyboard_status(keys, sizeof keys);
    snprintf(out, size, "\"card\":\"%s\",\"radio\":\"%s\",\"keyboard\":%s", CARD[card_state()], radio_state(), keys);
}


esp_err_t remote_start(void) {
    static const httpd_uri_t URIS[] = {
        {.uri = "/type", .method = HTTP_POST, .handler = type_post},
        {.uri = "/applications", .method = HTTP_POST, .handler = applications_post},
    };
    static const web_device_t DEVICE = {
        .name = "tab5", .help = HELP, .uris = URIS, .uri_count = sizeof URIS / sizeof URIS[0], .status = status_own,
    };
    return web_start(&DEVICE);
}
