#pragma once

#include <stdbool.h>

#include "esp_http_server.h"
#include "lvgl.h"

// The girl on this Tab5: her pack and the scene behind her, from the card (ADR-015): xiaoman/faces/<name>.bin and
// xiaoman/scenes/<name>.bin

// Read her into memory: the girl last chosen, else the first on the card. False if there is none to show. At start, before
// the screen's views
bool girl_load(void);

// Why she is not here, in words for the screen; "" when she is
const char *girl_problem(void);

// Her name as her files have it ("deepseek"); "" for none
const char *girl_name(void);

// Whether a character ("Claude-chan") has her pack on the card; and make her the girl here, after a restart, which follows.
// Not on the screen's task
bool girl_there(const char *character);
void girl_change(const char *character);

// The picture behind her, the whole screen; NULL if she has none
const lv_image_dsc_t *girl_scene(void);

// POST /face: the body is a girl's pack, which goes on the card and makes her the one chosen. POST /scene?name=<girl>: the
// body is the picture behind her
esp_err_t girl_face_post(httpd_req_t *req);
esp_err_t girl_scene_post(httpd_req_t *req);
