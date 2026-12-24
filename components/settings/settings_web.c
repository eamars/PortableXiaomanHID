#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "her.h"
#include "her_face.h"
#include "hx.h"
#include "settings.h"
#include "web.h"

#define TAG "Settings"


bool settings_web_hers(httpd_req_t *req) {
    if (her_on()) {
        web_reply(req, "409 Conflict", "text/plain", "hers alone to change: ask her. (For another agent to drive her, turn hers off: "
                  "POST /her?on=0)\n");
    }
    return !her_on();
}

// Put on an item of her wardrobe (item=<name>), or take off her accessory or makeup (item=none&kind=accessory|makeup)
static esp_err_t wear_post(httpd_req_t *req) {
    static const char *const KEYS[WEAR_KINDS] = {"outfit", "accessory", "makeup"};
    if (!settings_web_hers(req)) {
        return ESP_OK;
    }
    web_seen("the remote control dressed her");      // something to show: the screen lights (ADR-012)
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
    if (!settings_hers(KEYS[kind], item, "the remote control", err, sizeof err)) {
        return web_reply(req, "400 Bad Request", "text/plain", err);
    }
    return web_reply(req, "200 OK", "text/plain", "ok\n");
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
        if (settings_here(s)) {
            buf_puts(&b, ",\"here\":true");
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
    const setting_t *s = settings_find(key);
    if (s != NULL && settings_here(s)) {
        return web_reply(req, "403 Forbidden", "text/plain", "changed on the device itself only\n");
    }
    if (!settings_set(key, value, err, sizeof err)) {
        return web_reply(req, "400 Bad Request", "text/plain", err);
    }
    ESP_LOGI(TAG, "Setting %s changed", key);
    return web_reply(req, "200 OK", "text/plain", "ok\n");
}


static const char HELP[] =
    "POST /wear?item=<name>          put one on, fading from what she wore; item=none&kind=accessory|makeup: none. Only while\n"
    "                                her own agent is off (/her?on=0): what she wears is hers alone to change\n"
    "GET  /settings                  a page of her settings, the same as on the device (ADR-009)\n"
    "GET  /settings/list             every setting as JSON: key, page, label, about, kind, careful (ask: its\n"
    "                                question, %s the new value), value, choices; here: changed on the\n"
    "                                device itself only\n"
    "POST /settings?key=her.agent    the body is the new value (\"on\", a choice's label, typed text); an action is done\n";

esp_err_t settings_web_start(void) {
    static const httpd_uri_t URIS[] = {
        {.uri = "/wear", .method = HTTP_POST, .handler = wear_post},
        {.uri = "/settings", .method = HTTP_GET, .handler = settings_page_get},
        {.uri = "/settings/list", .method = HTTP_GET, .handler = settings_list_get},
        {.uri = "/settings", .method = HTTP_POST, .handler = settings_post},
    };
    return web_add(URIS, sizeof URIS / sizeof URIS[0], HELP);
}
