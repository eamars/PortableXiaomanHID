#include "card_files.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "card.h"
#include "esp_log.h"
#include "web.h"

#define TAG "Files"
#define COMING "/coming.part"

typedef struct {
    FILE *f;
    size_t at, total;
} coming_t;


bool file_name_ok(const char *s) {
    size_t n = 0;
    for (; s[n]; n++) {
        if (!isalnum((unsigned char) s[n]) && s[n] != '-' && s[n] != '_') {
            return false;
        }
    }
    return n > 0 && n < FILE_NAME_LEN;
}


static esp_err_t sink(void *ctx, const void *data, size_t len) {
    coming_t *c = ctx;
    if (fwrite(data, 1, len, c->f) != len) {
        return ESP_FAIL;
    }
    c->at += len;
    web_upload_progress(c->at, c->total);
    return ESP_OK;
}


esp_err_t file_receive(httpd_req_t *req, const char *folder, char *path, size_t path_size) {
    if (card_state() == CARD_NONE) {
        web_reply(req, "503 Service Unavailable", "text/plain", "no SD card\n");
        return ESP_ERR_NOT_FOUND;
    }
    mkdir(HER_FOLDER, 0777);
    mkdir(folder, 0777);
    snprintf(path, path_size, "%s" COMING, folder);
    coming_t c = {.f = fopen(path, "wb"), .total = req->content_len};
    web_upload_progress(0, c.total);
    esp_err_t ret = c.f != NULL ? web_receive(req, sink, &c) : ESP_FAIL;
    if (c.f != NULL && fclose(c.f) != 0) {
        ret = ESP_FAIL;
    }
    if (ret != ESP_OK || c.at != c.total) {
        ESP_LOGE(TAG, "Upload to %s failed after %u of %u bytes (%s)", path, (unsigned) c.at, (unsigned) c.total, strerror(errno));
        unlink(path);
        web_reply(req, "500 Internal Server Error", "text/plain", "not written to the card\n");
        return ESP_FAIL;
    }
    return ESP_OK;
}


esp_err_t file_place(const char *path, const char *folder, const char *name) {
    char to[FILE_PATH_LEN];
    snprintf(to, sizeof to, "%s/%s.bin", folder, name);
    unlink(to);                     // FAT does not rename over a file
    return rename(path, to) == 0 ? ESP_OK : ESP_FAIL;
}
