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
#define FACE_PACK_VERSION 3
#define FACE_PACK_NAME_LEN 32
#define FACE_PACK_MAX_IMAGES 1024

// FORMAT_RUNS: each row's runs of stored pixels (tools/face_bake/bake_board.py, encode_runs), after a table of where each
// row's runs start (h + 1 offsets from the image's start)
enum { FORMAT_RGB565 = 0, FORMAT_RGB565A8 = 1, FORMAT_TEXT = 2, FORMAT_RUNS = 3 };

typedef struct __attribute__((packed)) {
    char magic[4];
    uint32_t version;
    uint32_t count;
} pack_header_t;

// x and y signed, the format in 16 bits and the layer's depth beside it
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


esp_err_t face_pack_init(void) {
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "face");
    ESP_RETURN_ON_FALSE(part != NULL, ESP_ERR_NOT_FOUND, TAG, "no `face` partition");

    const void *map = NULL;
    esp_partition_mmap_handle_t handle;
    ESP_RETURN_ON_ERROR(esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &map, &handle), TAG, "mmap");

    const pack_header_t *head = map;
    if (memcmp(head->magic, FACE_PACK_MAGIC, 4) != 0 || head->count == 0 || head->count > FACE_PACK_MAX_IMAGES) {
        ESP_LOGE(TAG, "No face in the `face` partition (write one with idf.py flash or the remote control's /face)");
        esp_partition_munmap(handle);
        return ESP_ERR_INVALID_STATE;
    }
    if (head->version != FACE_PACK_VERSION) {
        ESP_LOGE(TAG, "The face in the `face` partition is of version %" PRIu32 ", not %d: bake it again "
                 "(tools/face_bake/bake_board.py) and upload it", head->version, FACE_PACK_VERSION);
        esp_partition_munmap(handle);
        return ESP_ERR_INVALID_STATE;
    }

    images = heap_caps_calloc(head->count, sizeof(pack_image_t), HEAPS_CAPS_ALLOC_DEFAULT_FLAGS);
    ESP_RETURN_ON_FALSE(images != NULL, ESP_ERR_NO_MEM, TAG, "table");

    uint32_t bytes = 0, end = sizeof(pack_header_t) + head->count * sizeof(pack_entry3_t);
    for (uint32_t i = 0; i < head->count; i++) {
        const pack_entry3_t e = ((const pack_entry3_t *) (head + 1))[i];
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
        end = e.offset + e.size > end ? e.offset + e.size : end;
    }

    // Her face is copied into PSRAM and the flash let go: while any flash is mapped, every write to flash (her storage,
    // settings) switches the cache off, PSRAM with it, and the screen stops for each erase (ADR-010). Kept in flash only
    // if it would not leave the rest of the firmware its PSRAM (FACE_PSRAM_LEFT): without it nothing else starts
    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    uint8_t *copy = free_psram >= end + FACE_PSRAM_LEFT ? heap_caps_malloc(end, MALLOC_CAP_SPIRAM) : NULL;
    if (copy != NULL) {
        memcpy(copy, map, end);
        for (uint32_t i = 0; i < image_count; i++) {
            images[i].image.dsc.data = copy + (images[i].image.dsc.data - (const uint8_t *) map);
        }
        esp_partition_munmap(handle);
        ESP_LOGI(TAG, "Face: %" PRIu32 " images, %" PRIu32 " KB, in PSRAM", image_count, bytes / 1024);
    } else {
        ESP_LOGW(TAG, "Face: %" PRIu32 " images, %" PRIu32 " KB, read from flash (%u KB of PSRAM free, %u KB kept for the "
                 "rest): each flash erase stops the screen", image_count, bytes / 1024, (unsigned) (free_psram / 1024),
                 (unsigned) (FACE_PSRAM_LEFT / 1024));
    }
    return ESP_OK;
}


const face_image_t *face_pack_find(const char *name) {
    for (uint32_t i = 0; i < image_count; i++) {
        if (strcmp(images[i].name, name) == 0) {
            return &images[i].image;
        }
    }
    return NULL;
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
