#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_http_server.h"
#include "lvgl.h"

// Where she is (ADR-015): the picture behind her, one of the places on the card. The girls share them, but for a place of
// her own (her bedroom). Each is xiaoman/locations/<place>_<light>.bin, her own <place>-<girl>_<light>.bin, the light being day,
// sunset or night: what the clock says is shown, or what there is (tools/face_bake/make_location.py). Only she goes from one to
// another, by her own choice

// Read the places, and the picture of the one she was last in. At start, before the screen's views
void location_load(void);

// The picture of the place she is in, the whole screen; NULL if the card has none. On the screen's task, or before it draws
const lv_image_dsc_t *location_picture(void);

// `show` is called on the screen's task with each new picture: another place, or the same in another light (`slowly`). It calls
// location_shown once it draws the one before no more, which is gone then. Before location_start
void location_on_change(void (*show)(const lv_image_dsc_t *picture, bool slowly));
void location_shown(void);

// The light follows the clock from now on
void location_start(void);

// For her go tool: the places, lines "<name><TAB><what it is>"; where she is, in words
const char *location_places(void);
void location_words(char *out, size_t size);
// She goes there. False, with why in err. Through settings_hers("location"), whose task this runs on
bool location_go(const char *place, char *err, size_t err_size);
// The same, inside a JSON object (no braces)
void location_status(char *out, size_t size);

// GET /locations: the places, and where she is. POST /go?to=<place>: for another agent that drives her, only while hers is
// off. POST /location?name=<place>_<light>: the body is that picture, onto the card
esp_err_t locations_get(httpd_req_t *req);
esp_err_t location_go_post(httpd_req_t *req);
esp_err_t location_post(httpd_req_t *req);
