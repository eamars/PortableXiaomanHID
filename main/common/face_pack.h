#ifndef FACE_PACK_H
#define FACE_PACK_H

#include <stdint.h>
#include "esp_err.h"
#include "lvgl.h"

// The character's face as baked by tools/face_bake/bake_board.py, read in place from the `face` partition: the base
// picture of each layout and each part's states, each at its place on the (rotated) panel

typedef struct {
    lv_image_dsc_t dsc;
    int16_t x, y;
} face_image_t;

// Map the partition and check it. Fails (and every lookup returns NULL) when no face has been written
esp_err_t face_pack_init(void);

// The base picture of a layout ("face", "talk" in landscape, "portrait"); NULL if there is none
const face_image_t *face_pack_base(const char *layout);

// A part's state on a layout, e.g. ("face", "eyeL", "closed"). NULL when the state is the base picture itself (the eyes
// open, the smile) or is not in the pack
const face_image_t *face_pack_part(const char *layout, const char *region, const char *state);

#endif  // FACE_PACK_H
