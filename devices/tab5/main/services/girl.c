#include "girl.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "card.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "face_pack.h"
#include "firmware.h"
#include "nvs.h"
#include "web.h"

#define TAG "Girl"

#define FACES HER_FOLDER "/faces"
#define SCENES HER_FOLDER "/scenes"
#define COMING "/coming.part"           // an upload until all of it is there
#define NVS_SPACE "her"
#define NVS_GIRL "girl"
#define NAME_LEN 24
#define PATH_LEN 80

static char name[NAME_LEN];
static const char *problem = "";
static lv_image_dsc_t scene;


const char *girl_problem(void) {
    return problem;
}

const char *girl_name(void) {
    return name;
}

const lv_image_dsc_t *girl_scene(void) {
    return scene.data != NULL ? &scene : NULL;
}


// A name fit for a file: letters, digits, - and _
static bool plain(const char *s) {
    size_t n = 0;
    for (; s[n]; n++) {
        if (!isalnum((unsigned char) s[n]) && s[n] != '-' && s[n] != '_') {
            return false;
        }
    }
    return n > 0 && n < NAME_LEN;
}


static bool there(const char *girl) {
    char path[PATH_LEN];
    struct stat st;
    snprintf(path, sizeof path, FACES "/%s.bin", girl);
    return stat(path, &st) == 0;
}


// The girl last chosen, if her pack is still on the card; else the first there
static bool choose(void) {
    nvs_handle_t h;
    size_t len = sizeof name;
    if (nvs_open(NVS_SPACE, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_str(h, NVS_GIRL, name, &len) != ESP_OK) {
            name[0] = '\0';
        }
        nvs_close(h);
    }
    if (name[0] && there(name)) {
        return true;
    }
    name[0] = '\0';
    DIR *d = opendir(FACES);
    for (struct dirent *e = d ? readdir(d) : NULL; e != NULL; e = readdir(d)) {
        char girl[NAME_LEN];
        const char *dot = strrchr(e->d_name, '.');
        if (dot == NULL || strcasecmp(dot, ".bin") || (size_t) (dot - e->d_name) >= sizeof girl) {
            continue;
        }
        memcpy(girl, e->d_name, dot - e->d_name);
        girl[dot - e->d_name] = '\0';
        if (plain(girl) && (!name[0] || strcmp(girl, name) < 0)) {
            strcpy(name, girl);
        }
    }
    if (d != NULL) {
        closedir(d);
    }
    return name[0] != '\0';
}


static void load_scene(void) {
    char path[PATH_LEN];
    size_t size;
    snprintf(path, sizeof path, SCENES "/%s.bin", name);
    uint8_t *data = card_read(path, &size);
    if (data == NULL) {
        return;                     // she stands before black
    }
    lv_image_header_t head;
    memcpy(&head, data, sizeof head);
    if (size < sizeof head || head.magic != LV_IMAGE_HEADER_MAGIC || head.cf != LV_COLOR_FORMAT_RGB565 ||
        head.stride != head.w * 2 || size != sizeof head + (size_t) head.stride * head.h) {
        ESP_LOGE(TAG, "%s is not a scene (tools/face_bake/make_scene.py)", path);
        heap_caps_free(data);
        return;
    }
    scene = (lv_image_dsc_t) {.header = head, .data_size = size - sizeof head, .data = data + sizeof head};
}


bool girl_load(void) {
    if (card_state() != CARD_READY) {
        return false;               // the screen says which (card_state)
    }
    if (!choose()) {
        problem = "The SD card has no face for her. Upload one: xh.py face <name>";
        return false;
    }
    char path[PATH_LEN];
    size_t size;
    snprintf(path, sizeof path, FACES "/%s.bin", name);
    void *pack = card_read(path, &size);
    if (pack == NULL || face_pack_use(pack, size) != ESP_OK) {
        heap_caps_free(pack);
        problem = "Her face on the SD card can't be read. Upload it again: xh.py face <name>";
        return false;
    }
    load_scene();
    return true;
}


// ---- New ones, over Wi-Fi --------------------------------------------------------------------------------------

typedef struct {
    FILE *f;
    size_t at, total;
} coming_t;

static esp_err_t sink(void *ctx, const void *data, size_t len) {
    coming_t *c = ctx;
    if (fwrite(data, 1, len, c->f) != len) {
        return ESP_FAIL;
    }
    c->at += len;
    web_upload_progress(c->at, c->total);
    return ESP_OK;
}


// The body into <folder>/coming.part, whole
static esp_err_t receive(httpd_req_t *req, const char *folder, char *path, size_t path_size) {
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


// Whose pack a file is: its text entry `name` (bake_board.py)
static bool pack_name(const char *path, char *out, size_t size) {
    struct __attribute__((packed)) {
        char magic[4];
        uint32_t version, count;
    } head;
    struct __attribute__((packed)) {
        char name[32];
        int16_t x, y;
        uint16_t w, h, format;
        int16_t depth;
        uint32_t offset, size;
    } e;
    bool found = false;
    FILE *f = fopen(path, "rb");
    if (f != NULL && fread(&head, sizeof head, 1, f) == 1 && memcmp(head.magic, "XFAC", 4) == 0) {
        for (uint32_t i = 0; i < head.count && !found && fread(&e, sizeof e, 1, f) == 1; i++) {
            if (strncmp(e.name, "name", sizeof e.name) == 0 && e.size > 0 && e.size < size) {
                found = fseek(f, (long) e.offset, SEEK_SET) == 0 && fread(out, 1, e.size, f) == e.size;
                out[e.size] = '\0';
            }
        }
    }
    if (f != NULL) {
        fclose(f);
    }
    return found && plain(out);
}


static esp_err_t put(const char *from, const char *folder, const char *girl) {
    char to[PATH_LEN];
    snprintf(to, sizeof to, "%s/%s.bin", folder, girl);
    unlink(to);                     // FAT does not rename over a file
    return rename(from, to) == 0 ? ESP_OK : ESP_FAIL;
}


esp_err_t girl_face_post(httpd_req_t *req) {
    char path[PATH_LEN], girl[NAME_LEN];
    if (receive(req, FACES, path, sizeof path) != ESP_OK) {
        return ESP_OK;
    }
    if (!pack_name(path, girl, sizeof girl)) {
        unlink(path);
        return web_reply(req, "400 Bad Request", "text/plain", "not a face pack (tools/face_bake/board/tab5/<name>.bin)\n");
    }
    if (put(path, FACES, girl) != ESP_OK) {
        return web_reply(req, "500 Internal Server Error", "text/plain", "not written to the card\n");
    }
    nvs_handle_t h;
    if (nvs_open(NVS_SPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, NVS_GIRL, girl);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "%s's face written, restarting", girl);
    web_reply(req, "200 OK", "text/plain", "ok, restarting\n");
    firmware_restart_soon();
    return ESP_OK;
}


esp_err_t girl_scene_post(httpd_req_t *req) {
    char path[PATH_LEN], girl[NAME_LEN];
    if (!web_query(req, "name", girl, sizeof girl) || !plain(girl)) {
        return web_reply(req, "400 Bad Request", "text/plain", "scene?name=<girl>\n");
    }
    if (receive(req, SCENES, path, sizeof path) != ESP_OK) {
        return ESP_OK;
    }
    if (put(path, SCENES, girl) != ESP_OK) {
        return web_reply(req, "500 Internal Server Error", "text/plain", "not written to the card\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok, shown at the next restart\n");
}
