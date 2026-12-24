#ifndef FACE_LAYERS_H
#define FACE_LAYERS_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

// Her face composed from her layers (a version 3 or 4 face pack, tools/face_bake/bake_board.py) into a frame the size of the
// screen, or of her part of it: her back, her skin, her nose, each eye (its white, its iris clipped by the white, its lashes), her brows, her
// mouth, her front hair and what she wears in it. A small turn of her head moves each layer by its depth; her gaze
// moves her irises. Only the rectangle that changed is composed again.

// The state of each part: the seed its layer comes from (e.g. "calm", "happy"), where she looks and how her head is
// turned (each -1 to 1)
typedef struct {
    const char *eyeL, *eyeR, *brows, *mouth, *face;
    float gaze_x, gaze_y;           // a share of the eye white's width and height
    float turn_x, turn_y;           // a full turn moves each layer by its depth times the layout's turn
    int16_t sway_x;                 // px her bangs swing across: nothing at their roots, all of it from her eyes down
    float iris_dx[2], iris_dy[2];   // px each iris (left, right) is moved by besides her gaze: its glide to a new seed's
    float dip_down, dip_in;         // her irises turned down and toward her nose (a blink): shares of the eye white's width
    float brow_dx[2], brow_dy[2];   // px each brow (left, right) is moved by: its glide to a new seed's place
    uint8_t face_opa;               // how much of `face`'s skin shows over her calm skin, 0 to 255: her blush fading
    const char *under;              // a skin under `face`'s (NULL: none): the blush before it, fading out
    uint8_t under_opa;              // how much of `under`'s skin shows over her calm skin, 0 to 255
    // What she wears (ADR-013): her outfit, her accessory and her makeup (NULL: a pack without a wardrobe draws its
    // `body`; no accessory; no makeup: her own mouths. A look of makeup is her mouths drawn made up). Through a change of one kind (`changing`: 1 her outfit, 2 her
    // accessory, 3 her makeup, 0 none), the new item at wear_new over the one before (`*_from`; NULL: none) at
    // wear_old; the other kinds as they are
    const char *outfit, *outfit_from, *accessory, *accessory_from, *look, *look_from;
    uint8_t changing, wear_new, wear_old;
} face_layers_state_t;

// The picture under her, which the frame starts from (RGB565, its rows row_px long, at least as large as the frame and
// kept by the caller): for a layout baked with nothing behind her. NULL, as at start: black. Before face_layers_open; or with her open, all of her composed anew after it (her_face_show)
void face_layers_behind(const uint16_t *picture, int32_t row_px);

// A second core composes half of each larger area from now on: a task there, of this priority. For a device whose other
// core has the time
void face_layers_two_cores(int core, unsigned priority);

// A device that puts her on the panel itself, not through LVGL: `show` is called for each band of the frame as soon as it is
// composed, while the next one is; then with NULL, when it waits until all of them are there. NULL: LVGL draws her
void face_layers_show_with(void (*show)(const lv_area_t *band));
bool face_layers_shown_already(void);

// Start composing a layout ("face", "talk", "portrait", "tab5") into `frame` (RGB565, w × h). False if the pack has none
bool face_layers_open(const char *layout, uint16_t *frame, int32_t w, int32_t h);

// Whether that layout is open and composed in that frame: showing it again needs only what changed since
bool face_layers_holds(const char *layout, const uint16_t *frame, int32_t w, int32_t h);

// Nothing is open or composed: her face is being taken off the screen or built again
void face_layers_close(void);

// Compose the parts of the frame that differ between the state shown and `state`, and show `state`; `all`: the whole
// frame. Nothing is composed where `skip` covers it (the planes over her, ADR-010): it is left behind until
// face_layers_reveal. The rectangles composed go into `done` (at most done_max, which is 4 or more); returns how many
int face_layers_show(const face_layers_state_t *state, bool all, const lv_area_t *skip, int skip_n, lv_area_t *done,
                     int done_max);

// Compose what was left behind in `area` (a plane over her has gone from it), but where `skip` still covers it
int face_layers_reveal(const lv_area_t *area, const lv_area_t *skip, int skip_n, lv_area_t *done, int done_max);

// Where her eyes are on the screen, in the layout open
void face_layers_eyes(int32_t *x, int32_t *y);

// Where the middle of a layer ("brow_sad_L") is on the screen, in the layout open. False when the pack has none
bool face_layers_centre(const char *key, float *x, float *y);

// Where a seed's iris of one eye (side 0 left, 1 right) is on the screen, in the layout open: its middle across and its
// bottom (each seed's iris is made whole from its bottom up). False when that seed has no iris
bool face_layers_iris(const char *seed, int side, float *x, float *y);

// What composing has cost since the previous call: frames composed, their mean and longest time, the mean share of
// the screen, for the log
void face_layers_take_stats(uint32_t *frames, uint32_t *mean_us, uint32_t *max_us, uint32_t *mean_area_pct);

#endif  // FACE_LAYERS_H
