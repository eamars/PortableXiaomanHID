#ifndef FACE_PART_H
#define FACE_PART_H

#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

// One part of the face (an eye with its brow, or the mouth) over the base picture. Each state is a sprite from the
// face pack; changing state cross-fades from one sprite to the next inside the part's rectangles. A part can also play
// a short sequence of states (a blink, a laugh) and then return to its rest state.

#define FACE_PART_STEPS 8
#define FACE_PART_REST NULL        // as a step's state: the part's rest state, whatever it is when the step comes

typedef struct {
    const char *state;              // FACE_PART_REST: the rest state
    uint16_t fade_ms;
    uint16_t hold_ms;
} face_step_t;

typedef struct {
    const char *region;             // "eyeL", "eyeR", "mouth"
    const char *layout;             // "face", "talk"
    lv_obj_t *img[2];
    const char *state;
    const char *rest;
    bool hidden;
    lv_anim_t fade;
    bool fade_out_old;              // the old sprite reaches outside the new one: fade it out as the new fades in
    face_step_t steps[FACE_PART_STEPS];
    uint8_t step_count, step_at;
    uint32_t step_until_ms;
} face_part_t;

void face_part_create(face_part_t *part, lv_obj_t *parent, const char *region, const char *rest);

// Show a state, cross-fading over fade_ms (0: at once). Stops a sequence being played
void face_part_set(face_part_t *part, const char *state, uint16_t fade_ms);

// The state the part returns to after a sequence; shown now unless a sequence is playing
void face_part_rest(face_part_t *part, const char *rest, uint16_t fade_ms);

// Play a sequence of states, then return to rest (at once if the last step was a cut, fade_ms 0)
void face_part_play(face_part_t *part, const face_step_t *steps, uint8_t count);

bool face_part_playing(const face_part_t *part);

// Call every few ms: advances the sequence
void face_part_tick(face_part_t *part, uint32_t now_ms);

// The layout's sprites (the face alone or beside the bubble); and hiding the part while the face moves
void face_part_set_layout(face_part_t *part, const char *layout);
void face_part_hide(face_part_t *part, bool hidden);

#endif  // FACE_PART_H
