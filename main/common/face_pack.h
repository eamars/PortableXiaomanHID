#ifndef FACE_PACK_H
#define FACE_PACK_H

#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

// The character's face as baked by tools/face_bake/bake_board.py, read in place from the `face` partition: the base
// picture of each layout and each part's states, each at its place on the (rotated) panel

typedef struct {
    lv_image_dsc_t dsc;             // for a text entry: its bytes in data and data_size
    int16_t x, y;                   // may be off the panel (version 3: a layer reaches past it by what a turn moves)
    int16_t depth;                  // version 3: how far a head turn moves the layer, in thousandths of a full turn
    bool runs;                      // version 3: stored as runs of each row, not as whole rows (face_layers.c reads it)
} face_image_t;

// Map the partition and check it. Fails (and every lookup returns NULL) when no face has been written
esp_err_t face_pack_init(void);

// The base picture of a layout ("face", "talk" in landscape, "portrait"); NULL if there is none
const face_image_t *face_pack_base(const char *layout);

// A part's state on a layout, e.g. ("face", "eyeL", "closed"). NULL when the state is the base picture itself (the eyes
// open, the smile) or is not in the pack
const face_image_t *face_pack_part(const char *layout, const char *region, const char *state);

// 2: each part's states as whole sprites (face_part). 3: her layers, which face_layers composes. 0: no face
int face_pack_version(void);

// Any entry by its name, e.g. "face/eyelash_calm_L" or "expressions"; NULL if it is not in the pack
const face_image_t *face_pack_find(const char *name);

// A text entry of the pack ("faces"), as a string of ours (kept for the pack's life); NULL if the pack has none
const char *face_pack_text(const char *name);

#endif  // FACE_PACK_H
