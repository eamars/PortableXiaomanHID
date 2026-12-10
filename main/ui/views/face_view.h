#ifndef FACE_VIEW_H
#define FACE_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"

// Her face on the whole screen: the base picture, the eyes and the mouth over it, and the speech bubble. She blinks
// and looks around by herself, looks at a touch and reacts to it, and changes expression and talks when told to.
// Every function but face_view_create takes the LVGL lock itself, so any task may call it.

// Build the view on the screen, turned as the remote control last set it. With no face in flash it says so
void face_view_create(lv_obj_t *screen);

// An emotion: neutral, smile, happy, laugh, wink, shy, surprised, thinking, sad, pout, sleepy, dizzy. It shows for
// 20 s, or while she speaks and 20 s after, then her face goes back to her mood. A moment (happy with closed eyes,
// laugh, wink, surprised, dizzy) shows for a second or two and settles first. False if unknown
bool face_view_express(const char *name);

// Her mood's expression, which her face rests on (ADR-004)
bool face_view_mood(const char *name);

// End the emotion shown now: her face goes back to her mood
void face_view_settle(void);

// A reaction of her body (ADR-004): `name` for `ms`, then the emotion `then` (or NULL: back to what she showed)
bool face_view_react(const char *name, uint32_t ms, const char *then);

// The motion her body feels, across the screen (to the right): its acceleration without gravity (m/s²) and gravity's
// share. Her bangs swing with it. Any task, no lock: the latest values are used
void face_view_motion(float ax, float hang);

// Push her bangs across as if moved (px/s), to see them swing without moving the unit
void face_view_nudge(float vx);

// Asleep: the screen dark and her face still; awake: the screen lit, her eyes heavy for a moment
void face_view_sleep(bool asleep);

// How the screen is turned now: 0, 90, 180 or 270
int face_view_rotation(void);

// Milliseconds since a finger last touched the screen (UINT32_MAX if never)
uint32_t face_view_touch_ago_ms(void);

// Look somewhere (left, right, up, down, or at you: centre) for hold_ms, then look around by herself again.
// False if the direction is unknown
bool face_view_look(const char *direction, uint32_t hold_ms);

// Say a text (UTF-8) in the speech bubble, typed out while her mouth talks
void face_view_say(const char *text);

// Cycle through the expressions and lines by herself, to measure the screen
void face_view_demo(bool on);

// Turn the screen: 0 or 180 degrees portrait, 90 or 270 landscape. Kept across restarts
bool face_view_rotate(int degrees);

// Before the face partition is rewritten: take every picture off the screen and show a message
void face_view_stop(const char *message);

// The touches since the previous call, as a JSON array of {"x","y","ms","kind"} (kind: tap, pat); returns its length
size_t face_view_take_touches(char *buf, size_t size);

// The taps and pats since the previous call, and how long ago the last one was, for her harness (kept apart from
// face_view_take_touches, which the remote control empties)
void face_view_take_touch_counts(unsigned *taps, unsigned *pats, uint32_t *last_ago_ms);

// A touch from the remote control, as the touch screen gives one: a finger down at (x, y) on the screen as she is
// drawn (she looks at it), or a tap (she reacts)
bool face_view_touch(int32_t x, int32_t y, bool tap);

// Her state, as a JSON object: expression, where she looks, layout, whether she is talking, the demo
size_t face_view_status(char *buf, size_t size);

#endif  // FACE_VIEW_H
