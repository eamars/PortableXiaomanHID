#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_http_server.h"

// Files that come over the network onto the card, each whole before it takes its place

#define FILE_NAME_LEN 24
#define FILE_PATH_LEN 80

// A name fit for a file: letters, digits, - and _
bool file_name_ok(const char *name);

// The body into a new file in this folder (made if need be), its path in `path`. When it fails, the request is answered
esp_err_t file_receive(httpd_req_t *req, const char *folder, char *path, size_t path_size);

// That file as <folder>/<name>.bin, in place of the one there
esp_err_t file_place(const char *path, const char *folder, const char *name);
