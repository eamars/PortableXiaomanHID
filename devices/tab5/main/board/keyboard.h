#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The Tab5's keyboard: read in its own task, found again when it is taken off and put back

// Once the board has its 5 V on (board_start)
void keyboard_start(void);

// Whether it is on and read: where it is, no keyboard is drawn on the screen (ADR-015)
bool keyboard_present(void);

// The next key pressed, in order: a character, or LVGL's LV_KEY_ for the others, with KEY_HELD when it repeats because it
// is held. False when none waits
#define KEY_HELD 0x80000000u
#define KEY_LANGUAGE 0x40000000u        // Ctrl and Space: Chinese or English
bool keyboard_next(uint32_t *key);

// A key as if it was pressed there, for the remote control
void keyboard_type(uint32_t key);

// Its two lights, each a colour (0xRRGGBB, 0 dark): the left one, the right one. Shown within 50 ms, and again when it was
// taken off and put back
void keyboard_lights(uint32_t left, uint32_t right);

// As JSON
void keyboard_status(char *out, size_t len);
