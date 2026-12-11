#include "face_pack.h"

#include <stdio.h>
#include <string.h>

#include "app_cfg.h"
#include <inttypes.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"

#define TAG "FacePack"

#define FACE_PACK_MAGIC "XFAC"
#define FACE_PACK_VERSION_SPRITES 2
#define FACE_PACK_VERSION_LAYERS 3
#define FACE_PACK_NAME_LEN 32
#define FACE_PACK_MAX_IMAGES 512

// FORMAT_RUNS: each row's runs of stored pixels (tools/face_bake/bake_board.py, encode_runs), after a table of where each
// row's runs start (h + 1 offsets from the image's start)
enum { FORMAT_RGB565 = 0, FORMAT_RGB565A8 = 1, FORMAT_TEXT = 2, FORMAT_RUNS = 3 };

typedef struct __attribute__((packed)) {
    char magic[4];
    uint32_t version;
    uint32_t count;
} pack_header_t;

typedef struct __attribute__((packed)) {
    char name[FACE_PACK_NAME_LEN];
    uint16_t x, y, w, h;
    uint32_t format, offset, size;
} pack_entry_t;

// Version 3: x and y signed, the format in 16 bits and the layer's depth beside it
typedef struct __attribute__((packed)) {
    char name[FACE_PACK_NAME_LEN];
    int16_t x, y;
    uint16_t w, h, format;
    int16_t depth;
    uint32_t offset, size;
} pack_entry3_t;

typedef struct {
    char name[FACE_PACK_NAME_LEN];
    face_image_t image;
} pack_image_t;

static pack_image_t *images = NULL;
static uint32_t image_count = 0;
static int version = 0;


esp_err_t face_pack_init(void) {
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "face");
    ESP_RETURN_ON_FALSE(part != NULL, ESP_ERR_NOT_FOUND, TAG, "no `face` partition");

    const void *map = NULL;
    esp_partition_mmap_handle_t handle;
    ESP_RETURN_ON_ERROR(esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &map, &handle), TAG, "mmap");

    const pack_header_t *head = map;
    if (memcmp(head->magic, FACE_PACK_MAGIC, 4) != 0 ||
        (head->version != FACE_PACK_VERSION_SPRITES && head->version != FACE_PACK_VERSION_LAYERS) ||
        head->count == 0 || head->count > FACE_PACK_MAX_IMAGES) {
        ESP_LOGE(TAG, "No face in the `face` partition (write one with idf.py flash or the remote control's /face)");
        esp_partition_munmap(handle);
        return ESP_ERR_INVALID_STATE;
    }

    version = (int) head->version;
    const bool layers = version == FACE_PACK_VERSION_LAYERS;
    if (!layers) {
        // Drawn from PSRAM: read through the flash cache, the parts took most of each refresh to draw. Her layers
        // stay in flash: the compositor reads them row by row, as the cache reads best, and they would fill PSRAM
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
    }

    images = heap_caps_calloc(head->count, sizeof(pack_image_t), HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    ESP_RETURN_ON_FALSE(images != NULL, ESP_ERR_NO_MEM, TAG, "table");

    uint32_t bytes = 0;
    for (uint32_t i = 0; i < head->count; i++) {
        pack_entry3_t e;
        if (layers) {
            e = ((const pack_entry3_t *) (head + 1))[i];
        } else {
            const pack_entry_t *o = &((const pack_entry_t *) (head + 1))[i];
            e = (pack_entry3_t) {.x = (int16_t) o->x, .y = (int16_t) o->y, .w = o->w, .h = o->h,
                                 .format = (uint16_t) o->format, .depth = 0, .offset = o->offset, .size = o->size};
            memcpy(e.name, o->name, FACE_PACK_NAME_LEN);
        }
        const uint32_t px = (uint32_t) e.w * e.h;
        const uint32_t need = e.format == FORMAT_RGB565A8 ? px * 3 : e.format == FORMAT_RGB565 ? px * 2 : e.size;
        const uint32_t *rows = (const uint32_t *) ((const uint8_t *) map + e.offset);
        const bool runs_ok = e.format != FORMAT_RUNS ||
                             (e.offset % 4 == 0 && e.size >= 4u * (e.h + 1u) && e.offset + e.size <= part->size &&
                              rows[0] == 4u * (e.h + 1u) && rows[e.h] == e.size);
        if (e.offset + e.size > part->size || e.size != need || e.format > FORMAT_RUNS || !runs_ok) {
            ESP_LOGE(TAG, "Image %" PRIu32 " (%.*s) is damaged", i, FACE_PACK_NAME_LEN, e.name);
            continue;
        }
        pack_image_t *img = &images[image_count++];
        memcpy(img->name, e.name, FACE_PACK_NAME_LEN);
        img->name[FACE_PACK_NAME_LEN - 1] = '\0';
        img->image.x = e.x;
        img->image.y = e.y;
        img->image.depth = e.depth;
        img->image.runs = e.format == FORMAT_RUNS;
        img->image.dsc = (lv_image_dsc_t) {
            .header = {
                .magic = LV_IMAGE_HEADER_MAGIC,
                .cf = e.format == FORMAT_RGB565A8 ? LV_COLOR_FORMAT_RGB565A8 : e.format == FORMAT_RGB565 ?
                      LV_COLOR_FORMAT_RGB565 : LV_COLOR_FORMAT_RAW,
                .w = e.w,
                .h = e.h,
                .stride = (uint32_t) e.w * 2,
            },
            .data_size = e.size,
            .data = (const uint8_t *) map + e.offset,
        };
        bytes += e.size;
    }
    ESP_LOGI(TAG, "Face: %" PRIu32 " images, %" PRIu32 " KB", image_count, bytes / 1024);
    return ESP_OK;
}


int face_pack_version(void) {
    return image_count > 0 ? version : 0;
}


const face_image_t *face_pack_find(const char *name) {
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
    return face_pack_find(name);
}


const face_image_t *face_pack_part(const char *layout, const char *region, const char *state) {
    char name[FACE_PACK_NAME_LEN];
    snprintf(name, sizeof(name), "%s/%s/%s", layout, region, state);
    return face_pack_find(name);
}


const char *face_pack_text(const char *name) {
    // A few texts are asked for (her faces); each is copied once, with its end
    static struct {
        char name[32];
        char *text;
    } kept[4];
    for (size_t i = 0; i < sizeof kept / sizeof kept[0]; i++) {
        if (kept[i].text != NULL && strcmp(kept[i].name, name) == 0) {
            return kept[i].text;
        }
    }
    const face_image_t *t = face_pack_find(name);
    if (t == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < sizeof kept / sizeof kept[0]; i++) {
        if (kept[i].text == NULL) {
            char *text = heap_caps_malloc(t->dsc.data_size + 1, MALLOC_CAP_SPIRAM);
            if (text == NULL) {
                return NULL;
            }
            memcpy(text, t->dsc.data, t->dsc.data_size);
            text[t->dsc.data_size] = '\0';
            snprintf(kept[i].name, sizeof kept[i].name, "%s", name);
            kept[i].text = text;
            return text;
        }
    }
    return NULL;
}
