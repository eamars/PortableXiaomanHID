#ifndef FACE_VIEW_H
#define FACE_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"

// Her face on the unit's whole screen (her_face.h: what she shows and how she lives), and her speech bubble. A touch
// changes nothing on her face: it goes into her events in words (events.h), for whichever agent answers it (ADR-008).
// Any task may call these: each but face_view_create is a command the screen's task runs (screen.h).

// Build the view on the screen, turned as the remote control last set it. With no face in flash it says so
void face_view_create(lv_obj_t *screen);

// What her face needs before it is built, on the start's task (it reads flash, which the screen's task may not): her
// wardrobe, and what she wore. Then, once she is built, face_view_keep_orientation lets go of the layouts of the
// other orientation (ADR-013)
void face_view_start(void);
void face_view_keep_orientation(void);

// On the screen's task: her words or her demo on the screen (the screen stays on while they are)
bool face_view_showing(void);
// The screen's brightness, kept, and shown at once unless she is lying face down (ADR-011)
void face_view_brightness(uint8_t pct);

// How the screen is turned now: 0, 90, 180 or 270
int face_view_rotation(void);


// Say a text (UTF-8) in the speech bubble, typed out while her mouth talks. `whole`: it is all of it; if not, the next call
// brings it again with more (or fewer) words, and the bubble waits for them. Whole and empty: the bubble closes. For any task
void face_view_say(const char *text, bool whole);

// Cycle through the expressions and lines by herself, to measure the screen
void face_view_demo(bool on);

// Turn the screen: 0 or 180 degrees portrait, 90 or 270 landscape. Kept across restarts
bool face_view_rotate(int degrees);

// Before the face partition is rewritten: take every picture off the screen and show a message
void face_view_stop(const char *message);

// A touch from the remote control, as if a finger had made it: from (x, y) to (to_x, to_y) on the screen as she is
// drawn, `ms` long. It goes into her events as a real one does: a tap, taps, a hold or a stroke
bool face_view_touch(int32_t x, int32_t y, int32_t to_x, int32_t to_y, uint32_t ms);

// Her state, as a JSON object: expression, where she looks, layout, whether she is talking, the demo
size_t face_view_status(char *buf, size_t size);

#endif  // FACE_VIEW_H
