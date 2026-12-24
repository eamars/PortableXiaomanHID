#include "remote.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "card.h"
#include "chinese.h"
#include "display_stats.h"
#include "firmware.h"
#include "fonts.h"
#include "girl.h"
#include "her_face.h"
#include "her_web.h"
#include "keyboard.h"
#include "lights.h"
#include "panel.h"
#include "loader.h"
#include "location.h"
#include "radio.h"
#include "settings.h"
#include "sight.h"
#include "standby.h"
#include "talk_web.h"
#include "web.h"

#define TYPE_MAX 256

static const char HELP[] =
    "XiaomanHID remote control, on the Tab5\n"
    "GET  /status                    the firmware, Wi-Fi, memory, the card, the keyboard, its lights, the screen's state and hers\n"
    "GET  /stats                     what the display did since the previous /stats (refreshes, time, pixels), and the areas of\n"
    "                                her that go straight to the panel (her_areas)\n"
    "GET  /tasks?ms=2000             every task over a window: its share of both cores, priority, core, stack left\n"
    "GET  /log?from=N                the log from position N (header X-Log-Next: where the next read starts)\n"
    "GET  /screen                    what the screen shows, as LVGL draws it (BMP)\n"
    "GET  /camera                    a picture from its camera (JPEG); it is on only for the second or two this takes.\n"
    "                                Only when the camera is allowed, in the Tab5's own settings\n"
    "POST /face                      the body is a girl's face (tools/face_bake/board/tab5/<name>.bin), which goes on the\n"
    "                                card and makes her the girl here; restarts\n"
    "GET  /locations                 where she is, and the places she can be in\n"
    "POST /go?to=<place>             she goes there. Only while her own agent is off (/her?on=0): where she is is hers alone\n"
    "                                to choose\n"
    "POST /location?name=kitchen_day the body is a place's picture by day, at sunset or at night\n"
    "                                (board/tab5/locations/<name>.bin), on the card\n"
    "POST /font?name=text_30         the body is one of its fonts (tools/fonts/tab5/<name>.bin), on the card\n"
    "POST /pinyin                    the body is the dictionary of its Chinese typing (google/dict_pinyin.dat), on the card\n"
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
    char buf[1280], shared[1024];
    display_stats_describe(shared, sizeof shared);
    const panel_shown_t s = panel_shown_take();
    snprintf(buf, sizeof buf, "{%s,\"her_areas\":{\"count\":%lu,\"px\":%lu,\"wait_us\":%lu}}", shared,
             (unsigned long) s.calls, (unsigned long) s.px, (unsigned long) s.us);
    return web_reply_json(req, buf);
}


static esp_err_t camera_get(httpd_req_t *req) {
    uint8_t *jpeg;
    size_t size;
    const sight_t seen = sight_take(false, &jpeg, &size);
    if (seen == SIGHT_NOT_ALLOWED) {
        return web_reply(req, "403 Forbidden", "text/plain", "not allowed: Settings, Permissions, Camera on the Tab5 itself\n");
    }
    if (seen != SIGHT_SEEN) {
        return web_reply(req, "503 Service Unavailable", "text/plain", "no picture: the log says why\n");
    }
    httpd_resp_set_type(req, "image/jpeg");
    const esp_err_t sent = httpd_resp_send(req, (const char *) jpeg, size);
    free(jpeg);
    return sent;
}


static void status_own(char *out, size_t size) {
    static const char *const CARD[] = {[CARD_NONE] = "none", [CARD_NOT_HERS] = "no xiaoman folder", [CARD_READY] = "ready"};
    char keys[192], her[320], lights[80], screen[320], place[80];
    location_status(place, sizeof place);
    lights_status(lights, sizeof lights);
    keyboard_status(keys, sizeof keys);
    standby_describe(screen, sizeof screen);
    const bool here = her_face_status(her, sizeof her);
    snprintf(out, size, "\"card\":\"%s\",\"radio\":\"%s\",\"keyboard\":%s,\"lights\":%s,\"screen\":%s,%s,\"her\":{\"face\":%s,\"girl\":\"%s\"%s%s}", CARD[card_state()],
             radio_state(), keys, lights, screen, place, here ? "true" : "false", girl_name(), here ? "," : "", here ? her : "");
}


esp_err_t remote_start(void) {
    static const httpd_uri_t URIS[] = {
        {.uri = "/type", .method = HTTP_POST, .handler = type_post},
        {.uri = "/applications", .method = HTTP_POST, .handler = applications_post},
        {.uri = "/stats", .method = HTTP_GET, .handler = stats_get},
        {.uri = "/camera", .method = HTTP_GET, .handler = camera_get},
        {.uri = "/face", .method = HTTP_POST, .handler = girl_face_post},
        {.uri = "/locations", .method = HTTP_GET, .handler = locations_get},
        {.uri = "/go", .method = HTTP_POST, .handler = location_go_post},
        {.uri = "/location", .method = HTTP_POST, .handler = location_post},
        {.uri = "/font", .method = HTTP_POST, .handler = font_post},
        {.uri = "/pinyin", .method = HTTP_POST, .handler = chinese_post},
    };
    static const web_device_t DEVICE = {
        .name = "tab5", .help = HELP, .uris = URIS, .uri_count = sizeof URIS / sizeof URIS[0], .status = status_own,
        .seen = standby_show, .finger_made = display_probe_indev, .finger_moved = display_probe_touched,
    };
    const esp_err_t ret = web_start(&DEVICE);
    if (ret == ESP_OK) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(her_web_start());
        ESP_ERROR_CHECK_WITHOUT_ABORT(talk_web_start());
        ESP_ERROR_CHECK_WITHOUT_ABORT(settings_web_start());
        ESP_ERROR_CHECK_WITHOUT_ABORT(standby_web_start());
    }
    return ret;
}
