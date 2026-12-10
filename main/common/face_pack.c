#include "face_pack.h"

#include <stdio.h>
#include <string.h>

#include "app_cfg.h"
#include <inttypes.h>
#include "esp_check.h"
#include "esp_log.h"
#include "esp_partition.h"

#define TAG "FacePack"

#define FACE_PACK_MAGIC "XFAC"
#define FACE_PACK_VERSION 1
#define FACE_PACK_NAME_LEN 32
#define FACE_PACK_MAX_IMAGES 128

enum { FORMAT_RGB565 = 0, FORMAT_RGB565A8 = 1 };

typedef struct __attribute__((packed)) {
    char magic[4];
    uint32_t version;
    uint16_t width, height;
    uint32_t count;
} pack_header_t;

typedef struct __attribute__((packed)) {
    char name[FACE_PACK_NAME_LEN];
    uint16_t x, y, w, h;
    uint32_t format, offset, size;
} pack_entry_t;

typedef struct {
    char name[FACE_PACK_NAME_LEN];
    face_image_t image;
} pack_image_t;

static pack_image_t *images = NULL;
static uint32_t image_count = 0;


esp_err_t face_pack_init(void) {
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "face");
    ESP_RETURN_ON_FALSE(part != NULL, ESP_ERR_NOT_FOUND, TAG, "no `face` partition");

    const void *map = NULL;
    esp_partition_mmap_handle_t handle;
    ESP_RETURN_ON_ERROR(esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &map, &handle), TAG, "mmap");

    const pack_header_t *head = map;
    if (memcmp(head->magic, FACE_PACK_MAGIC, 4) != 0 || head->version != FACE_PACK_VERSION ||
        head->count == 0 || head->count > FACE_PACK_MAX_IMAGES) {
        ESP_LOGE(TAG, "No face in the `face` partition (write one with idf.py flash or the remote control's /face)");
        esp_partition_munmap(handle);
        return ESP_ERR_INVALID_STATE;
    }
    if (head->width != FACE_SCREEN_W || head->height != FACE_SCREEN_H) {
        ESP_LOGE(TAG, "The face is baked for %ux%u, the screen is %ux%u", head->width, head->height,
                 FACE_SCREEN_W, FACE_SCREEN_H);
        esp_partition_munmap(handle);
        return ESP_ERR_INVALID_SIZE;
    }

    // Drawn from PSRAM: read through the flash cache, the parts took most of each refresh to draw
    const pack_entry_t *last = (const pack_entry_t *) (head + 1);
    uint32_t used = 0;
    for (uint32_t i = 0; i < head->count; i++) {
        if (last[i].offset + last[i].size > used && last[i].offset + last[i].size <= part->size) {
            used = last[i].offset + last[i].size;
        }
    }
    uint8_t *copy = heap_caps_malloc(used, MALLOC_CAP_SPIRAM);
    ESP_RETURN_ON_FALSE(copy != NULL, ESP_ERR_NO_MEM, TAG, "no room in PSRAM for the face (%" PRIu32 " bytes)", used);
    memcpy(copy, map, used);
    esp_partition_munmap(handle);
    map = copy;
    head = map;

    images = heap_caps_calloc(head->count, sizeof(pack_image_t), HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    ESP_RETURN_ON_FALSE(images != NULL, ESP_ERR_NO_MEM, TAG, "table");

    const pack_entry_t *entries = (const pack_entry_t *) (head + 1);
    uint32_t bytes = 0;
    for (uint32_t i = 0; i < head->count; i++) {
        const pack_entry_t *e = &entries[i];
        const uint32_t px = (uint32_t) e->w * e->h;
        const uint32_t need = e->format == FORMAT_RGB565A8 ? px * 3 : px * 2;
        if (e->offset + e->size > part->size || e->size != need ||
            (e->format != FORMAT_RGB565 && e->format != FORMAT_RGB565A8)) {
            ESP_LOGE(TAG, "Image %" PRIu32 " (%.*s) is damaged", i, FACE_PACK_NAME_LEN, e->name);
            continue;
        }
        pack_image_t *img = &images[image_count++];
        memcpy(img->name, e->name, FACE_PACK_NAME_LEN);
        img->name[FACE_PACK_NAME_LEN - 1] = '\0';
        img->image.x = (int16_t) e->x;
        img->image.y = (int16_t) e->y;
        img->image.dsc = (lv_image_dsc_t) {
            .header = {
                .magic = LV_IMAGE_HEADER_MAGIC,
                .cf = e->format == FORMAT_RGB565A8 ? LV_COLOR_FORMAT_RGB565A8 : LV_COLOR_FORMAT_RGB565,
                .w = e->w,
                .h = e->h,
                .stride = (uint32_t) e->w * 2,
            },
            .data_size = e->size,
            .data = (const uint8_t *) map + e->offset,
        };
        bytes += e->size;
    }
    ESP_LOGI(TAG, "Face: %" PRIu32 " images, %" PRIu32 " KB", image_count, bytes / 1024);
    return ESP_OK;
}


static const face_image_t *find(const char *name) {
    for (uint32_t i = 0; i < image_count; i++) {
        if (strcmp(images[i].name, name) == 0) {
            return &images[i].image;
        }
    }
    return NULL;
}


const face_image_t *face_pack_base(const char *layout) {
    char name[FACE_PACK_NAME_LEN];
    snprintf(name, sizeof(name), "%s/base", layout);
    return find(name);
}


const face_image_t *face_pack_part(const char *layout, const char *region, const char *state) {
    char name[FACE_PACK_NAME_LEN];
    snprintf(name, sizeof(name), "%s/%s/%s", layout, region, state);
    return find(name);
}
