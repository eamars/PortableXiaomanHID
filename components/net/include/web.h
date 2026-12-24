#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_http_server.h"
#include "lvgl.h"

// The web interface every device serves on port 80: its status, its log, its tasks, its screen as a picture, a finger
// on it, new firmware, a restart. A device adds its own requests to these, and says what is its own in web_device_t.

typedef struct {
    const char *name;               // the device, as its folder in devices/: "face", "tab5" (xh.py takes its build)
    const char *help;               // GET /: the requests it answers, in words
    const httpd_uri_t *uris;        // its own requests
    size_t uri_count;
    // Its own part of GET /status: members of the JSON object, none first or last with a comma ("\"her\":{...}")
    void (*status)(char *out, size_t size);
    // The rest may be NULL
    void (*busy)(bool on);          // a request is being answered (true), or no longer
    void (*seen)(const char *why);  // something came that a person should see: a dark screen lights
    void (*finger_made)(lv_indev_t *indev);     // the input POST /press uses, once it is made
    void (*finger_moved)(lv_indev_t *indev);    // a finger came, moved or left on it now
} web_device_t;

// Serve them. `device` is kept, not copied
esp_err_t web_start(const web_device_t *device);
// More requests, from a part two devices share, after web_start, and what GET / says of them. Both are kept, not copied
esp_err_t web_add(const httpd_uri_t *uris, size_t n, const char *help);
// Something came that a person should see (the device's `seen`)
void web_seen(const char *why);
bool web_running(void);
// Where the server's handle is kept (an httpd_handle_t *, as the Wi-Fi set-up takes it), which the set-up shares: its
// access point serves the provisioning app on the same port
void *web_server(void);
// Whether a firmware or a face is coming in
bool web_uploading(void);

// ---- For a device's own requests ----

#define WEB_CHUNK 4096      // a large answer or an upload goes in pieces of this

esp_err_t web_reply(httpd_req_t *req, const char *status, const char *type, const char *body);
esp_err_t web_reply_json(httpd_req_t *req, const char *json);
// A value of the request's query string; false if it is not there
bool web_query(httpd_req_t *req, const char *key, char *value, size_t size);
// The body as text, whole, with its end; false if it is too long or cut. web_small_body: and not empty
bool web_text_body(httpd_req_t *req, char *buf, size_t size);
bool web_small_body(httpd_req_t *req, char *buf, size_t size);
// A message of up to `max` bytes, to free; NULL, answered with `wanted`, if it is empty, too long or cut
char *web_message_body(httpd_req_t *req, size_t max, const char *wanted);
// The body in chunks, each handed to `write`
typedef esp_err_t (*web_sink_t)(void *ctx, const void *data, size_t len);
esp_err_t web_receive(httpd_req_t *req, web_sink_t write, void *ctx);
// How far an upload has got, after each of its pieces: logged, and kept over a reset for /status
void web_upload_progress(size_t bytes, size_t total);
// What is kept as lines from a position on: the lines from `from` as the body, and where the next read starts in a header
typedef size_t (*web_lines_t)(uint32_t from, char *out, size_t size, uint32_t *next);
esp_err_t web_lines_get(httpd_req_t *req, web_lines_t read, size_t size, const char *type, const char *next_hdr);
