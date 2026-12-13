#ifndef FACE_PACK_H
#define FACE_PACK_H

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

// The character's face as baked by tools/face_bake/bake_board.py, read in place from the `face` partition: the base
// picture of each layout and each part's states, each at its place on the (rotated) panel

typedef struct {
    lv_image_dsc_t dsc;             // for a text entry: its bytes in data and data_size
    int16_t x, y;                   // may be off the panel: a layer reaches past it by what a turn moves
    int16_t depth;                  // how far a head turn moves the layer, in thousandths of a full turn
    bool runs;                      // stored as runs of each row, not as whole rows (face_layers.c reads it)
} face_image_t;

// Map the partition and check it. Fails (and every lookup returns NULL) when no face has been written
esp_err_t face_pack_init(void);

// Any entry by its name, e.g. "face/eyelash_calm_L" or "expressions"; NULL if it is not in the pack
const face_image_t *face_pack_find(const char *name);

// Her wardrobe (ADR-013): its images ("<layout>/body@<item>", "<layout>/headwear@<item>") are not copied into PSRAM at
// start. face_pack_wear copies one item's, every layout's, and face_pack_find finds them from then on; face_pack_unwear
// lets them go. ESP_ERR_NO_MEM when PSRAM would keep less than keep_free; ESP_ERR_NOT_FOUND when the pack has no such
// item. Each face_pack_wear is matched by one face_pack_unwear, and an item's images go when the last is let go; an
// image let go must no longer be in what the screen composes. face_pack_wear reads flash: never on a task whose stack
// is in PSRAM (the screen's)
esp_err_t face_pack_wear(const char *item, size_t keep_free);
void face_pack_unwear(const char *item);

// A text entry of the pack ("faces"), as a string of ours (kept for the pack's life); NULL if the pack has none
const char *face_pack_text(const char *name);

#endif  // FACE_PACK_H
