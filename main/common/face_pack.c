#include "face_pack.h"

#include <stdio.h>
#include <string.h>

#include "app_cfg.h"
#include <inttypes.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define TAG "FacePack"

#define FACE_PACK_MAGIC "XFAC"
#define FACE_PACK_VERSION 4      // 4: her wardrobe (ADR-013); 3, without one, is read alike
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
    uint32_t offset;                // a wardrobe image's place in the partition: copied only while she wears it
    uint8_t *worn;                  // its copy in PSRAM while she wears it, else NULL
    uint16_t wearers;               // face_pack_wear calls not yet let go by face_pack_unwear
} pack_image_t;

static pack_image_t *images = NULL;
static uint32_t image_count = 0;
static const esp_partition_t *face_part;
static SemaphoreHandle_t wear_lock;     // putting on (the settings' task) and letting go (the screen's task)


// A wardrobe image (ADR-013): "<layout>/body@<item>" or "<layout>/headwear@<item>"
static bool of_wardrobe(const char *name) {
    return strchr(name, '@') != NULL;
}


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
    if (head->version != FACE_PACK_VERSION && head->version != 3) {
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
        img->offset = e.offset;
        if (of_wardrobe(img->name)) {
            img->image.dsc.data = NULL;             // in flash until she wears it (face_pack_wear)
            continue;
        }
        bytes += e.size;
        end = e.offset + e.size > end ? e.offset + e.size : end;
    }
    face_part = part;
    wear_lock = xSemaphoreCreateMutex();

    // Her face is copied into PSRAM and the flash let go: while any flash is mapped, every write to flash (her storage,
    // settings) switches the cache off, PSRAM with it, and the screen stops for each erase (ADR-010). Kept in flash only
    // if it would not leave the rest of the firmware its PSRAM (FACE_PSRAM_LEFT): without it nothing else starts
    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    uint8_t *copy = free_psram >= end + FACE_PSRAM_LEFT ? heap_caps_malloc(end, MALLOC_CAP_SPIRAM) : NULL;
    if (copy != NULL) {
        memcpy(copy, map, end);
        for (uint32_t i = 0; i < image_count; i++) {
            if (images[i].image.dsc.data != NULL) {
                images[i].image.dsc.data = copy + (images[i].image.dsc.data - (const uint8_t *) map);
            }
        }
        esp_partition_munmap(handle);
        ESP_LOGI(TAG, "Face: %" PRIu32 " images, %" PRIu32 " KB, in PSRAM", image_count, bytes / 1024);
    } else {
        for (uint32_t i = 0; i < image_count; i++) {
            if (of_wardrobe(images[i].name)) {
                images[i].image.dsc.data = (const uint8_t *) map + images[i].offset;   // all of her read from flash
            }
        }
        ESP_LOGW(TAG, "Face: %" PRIu32 " images, %" PRIu32 " KB, read from flash (%u KB of PSRAM free, %u KB kept for the "
                 "rest): each flash erase stops the screen", image_count, bytes / 1024, (unsigned) (free_psram / 1024),
                 (unsigned) (FACE_PSRAM_LEFT / 1024));
    }
    return ESP_OK;
}


const face_image_t *face_pack_find(const char *name) {
    for (uint32_t i = 0; i < image_count; i++) {
        if (strcmp(images[i].name, name) == 0) {
            return images[i].image.dsc.data != NULL ? &images[i].image : NULL;
        }
    }
    return NULL;
}


// Whether an image is of this wardrobe item: its name ends in "@<item>"
static bool of_item(const char *name, const char *item) {
    const char *at = strchr(name, '@');
    return at != NULL && strcmp(at + 1, item) == 0;
}


static esp_err_t wear_locked(const char *item, size_t keep_free) {
    uint32_t need = 0, found = 0, lo = UINT32_MAX, hi = 0;
    for (uint32_t i = 0; i < image_count; i++) {
        const pack_image_t *img = &images[i];
        if (!of_item(img->name, item)) {
            continue;
        }
        found++;
        if (img->image.dsc.data == NULL) {                 // neither copied nor read from flash
            need += img->image.dsc.data_size;
            lo = img->offset < lo ? img->offset : lo;
            hi = img->offset + img->image.dsc.data_size > hi ? img->offset + img->image.dsc.data_size : hi;
        }
    }
    if (found == 0) {
        return ESP_ERR_NOT_FOUND;
    }
    if (need == 0) {
        return ESP_OK;                              // worn already, or read from flash
    }
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < need + keep_free) {
        ESP_LOGW(TAG, "No room for %s: %" PRIu32 " KB wanted, %u KB of PSRAM free, %u KB kept for the rest", item,
                 need / 1024, (unsigned) (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024), (unsigned) (keep_free / 1024));
        return ESP_ERR_NO_MEM;
    }
    // Only its bytes mapped, and only while they are copied: while any flash is mapped, every write to flash stops the
    // screen
    const void *map = NULL;
    esp_partition_mmap_handle_t handle;
    ESP_RETURN_ON_ERROR(esp_partition_mmap(face_part, lo, hi - lo, ESP_PARTITION_MMAP_DATA, &map, &handle), TAG, "mmap");
    esp_err_t ret = ESP_OK;
    for (uint32_t i = 0; i < image_count && ret == ESP_OK; i++) {
        pack_image_t *img = &images[i];
        if (!of_item(img->name, item) || img->image.dsc.data != NULL) {
            continue;
        }
        img->worn = heap_caps_malloc(img->image.dsc.data_size, MALLOC_CAP_SPIRAM);
        if (img->worn == NULL) {
            ret = ESP_ERR_NO_MEM;
            break;
        }
        memcpy(img->worn, (const uint8_t *) map + (img->offset - lo), img->image.dsc.data_size);
        img->image.dsc.data = img->worn;
    }
    esp_partition_munmap(handle);
    return ret;
}


static void let_go(const char *item) {
    for (uint32_t i = 0; i < image_count; i++) {
        pack_image_t *img = &images[i];
        if (of_item(img->name, item) && img->wearers > 0 && --img->wearers == 0 && img->worn != NULL) {
            img->image.dsc.data = NULL;
            heap_caps_free(img->worn);
            img->worn = NULL;
        }
    }
}


esp_err_t face_pack_wear(const char *item, size_t keep_free) {
    xSemaphoreTake(wear_lock, portMAX_DELAY);
    const esp_err_t ret = wear_locked(item, keep_free);
    for (uint32_t i = 0; i < image_count; i++) {
        if (of_item(images[i].name, item)) {
            images[i].wearers++;        // on failure too: let_go below undoes it, and frees what was copied
        }
    }
    if (ret != ESP_OK) {
        let_go(item);
    }
    xSemaphoreGive(wear_lock);
    return ret;
}


void face_pack_unwear(const char *item) {
    xSemaphoreTake(wear_lock, portMAX_DELAY);
    let_go(item);
    xSemaphoreGive(wear_lock);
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
