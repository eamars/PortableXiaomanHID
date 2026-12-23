#include "girl.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "card.h"
#include "card_files.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "face_pack.h"
#include "firmware.h"
#include "fonts.h"
#include "nvs.h"
#include "web.h"

#define TAG "Girl"

#define FACES HER_FOLDER "/faces"
#define SCENES HER_FOLDER "/scenes"
#define NVS_SPACE "her"
#define NVS_GIRL "girl"

#define GIRLS_MAX 8

static char name[FILE_NAME_LEN];
static char girls[GIRLS_MAX][FILE_NAME_LEN];        // whose faces are on the card
static int girls_n;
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


static bool there(const char *girl) {
    for (int i = 0; i < girls_n; i++) {
        if (strcmp(girls[i], girl) == 0) {
            return true;
        }
    }
    return false;
}


static void keep(const char *girl) {
    nvs_handle_t h;
    if (nvs_open(NVS_SPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, NVS_GIRL, girl);
        nvs_commit(h);
        nvs_close(h);
    }
}


// Her files' name, from her character's: "Claude-chan" is claude
static void files_name(const char *character, char *girl, size_t size) {
    size_t n = 0;
    for (; character[n] != '\0' && character[n] != '-' && n + 1 < size; n++) {
        girl[n] = (char) tolower((unsigned char) character[n]);
    }
    girl[n] = '\0';
}

bool girl_there(const char *character) {
    char girl[FILE_NAME_LEN];
    files_name(character, girl, sizeof girl);
    return girl[0] != '\0' && there(girl);
}

void girl_change(const char *character) {
    char girl[FILE_NAME_LEN];
    files_name(character, girl, sizeof girl);
    if (strcmp(girl, name) != 0) {
        keep(girl);
        firmware_restart_soon();
    }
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
    DIR *d = opendir(FACES);
    for (struct dirent *e = d ? readdir(d) : NULL; e != NULL; e = readdir(d)) {
        char girl[FILE_NAME_LEN];
        const char *dot = strrchr(e->d_name, '.');
        if (dot == NULL || strcasecmp(dot, ".bin") || (size_t) (dot - e->d_name) >= sizeof girl) {
            continue;
        }
        memcpy(girl, e->d_name, dot - e->d_name);
        girl[dot - e->d_name] = '\0';
        if (file_name_ok(girl) && girls_n < GIRLS_MAX) {
            strcpy(girls[girls_n++], girl);
        }
    }
    if (d != NULL) {
        closedir(d);
    }
    if (!there(name)) {
        name[0] = '\0';
        for (int i = 0; i < girls_n; i++) {
            if (!name[0] || strcmp(girls[i], name) < 0) {
                strcpy(name, girls[i]);
            }
        }
    }
    return name[0] != '\0';
}


static void load_scene(void) {
    char path[FILE_PATH_LEN];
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
    if (!fonts_load()) {
        problem = "The SD card has no fonts for her words. Put them there: xh.py fonts";
        return false;
    }
    char path[FILE_PATH_LEN];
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
    return found && file_name_ok(out);
}


esp_err_t girl_face_post(httpd_req_t *req) {
    char path[FILE_PATH_LEN], girl[FILE_NAME_LEN];
    if (file_receive(req, FACES, path, sizeof path) != ESP_OK) {
        return ESP_OK;
    }
    if (!pack_name(path, girl, sizeof girl)) {
        unlink(path);
        return web_reply(req, "400 Bad Request", "text/plain", "not a face pack (tools/face_bake/board/tab5/<name>.bin)\n");
    }
    if (file_place(path, FACES, girl) != ESP_OK) {
        return web_reply(req, "500 Internal Server Error", "text/plain", "not written to the card\n");
    }
    keep(girl);
    ESP_LOGI(TAG, "%s's face written, restarting", girl);
    web_reply(req, "200 OK", "text/plain", "ok, restarting\n");
    firmware_restart_soon();
    return ESP_OK;
}


esp_err_t girl_scene_post(httpd_req_t *req) {
    char path[FILE_PATH_LEN], girl[FILE_NAME_LEN];
    if (!web_query(req, "name", girl, sizeof girl) || !file_name_ok(girl)) {
        return web_reply(req, "400 Bad Request", "text/plain", "scene?name=<girl>\n");
    }
    if (file_receive(req, SCENES, path, sizeof path) != ESP_OK) {
        return ESP_OK;
    }
    if (file_place(path, SCENES, girl) != ESP_OK) {
        return web_reply(req, "500 Internal Server Error", "text/plain", "not written to the card\n");
    }
    return web_reply(req, "200 OK", "text/plain", "ok, shown at the next restart\n");
}
