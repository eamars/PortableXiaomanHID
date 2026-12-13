#ifndef FACE_VIEW_H
#define FACE_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"

// Her face on the whole screen: the base picture, the eyes and the mouth over it, and the speech bubble. She blinks
// and looks around by herself, and changes expression and talks when told to. A touch changes nothing on her face: it
// goes into her events in words (events.h), for whichever agent answers it (ADR-008).
// Any task may call these: each but face_view_create is a command the screen's task runs (screen.h).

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

// The motion her body feels, across the screen (to the right): its acceleration without gravity (m/s²) and gravity's
// share. Her bangs swing with it. Any task, no lock: the latest values are used
void face_view_motion(float ax, float hang);

// Push her bangs across as if moved (px/s), to see them swing without moving the unit
void face_view_nudge(float vx);

// Asleep: the screen dark and her face still; awake: the screen lit, her face as it was
// On the screen's task (standby.c): her face's clock stopped while the screen is dark, and running again
void face_view_set_dark(bool dark);

// Her wardrobe (ADR-013): put on an outfit, accessory or look of makeup of hers by name ("none": no accessory, no
// makeup), fading from what she wore. False, with the reason in err, for an item she does not have. As JSON: what she wears, and every item
// (its name, kind, whether it is her own outfit, what it is in words)
// What her face needs before it is built, on the start's task (it reads flash, which the screen's task may not): her
// wardrobe, and what she wore. Then, once she is built, face_view_keep_orientation lets go of the layouts of the
// other orientation (ADR-013). face_view_wear copies out of flash too: on the settings' task (her `wardrobe.*`)
void face_view_start(void);
void face_view_keep_orientation(void);
typedef enum { WEAR_OUTFIT, WEAR_ACCESSORY, WEAR_MAKEUP, WEAR_KINDS } wear_kind_t;
// `by`: who changes it, in words ("you": she herself; NULL or "": the owner on a settings page), for the event she is
// told (her own change goes in her feed quietly)
bool face_view_wear(wear_kind_t kind, const char *item, const char *by, char *err, size_t err_size);
// Her wardrobe as lines "<kind><TAB><name><TAB><what it is>", for her agent's dress tool; what she wears, in words
size_t face_view_wardrobe_text(char *out, size_t size);
void face_view_worn_words(char *out, size_t size);
size_t face_view_wardrobe(char *buf, size_t size);
// What she was last told to wear of a kind ("" for none); false for a face without a wardrobe
bool face_view_worn(wear_kind_t kind, char *out, size_t size);
// Her items of a kind (but for outfits with "none" first) as a setting's choices: NUL-separated, ending with ""
int face_view_wardrobe_items(wear_kind_t kind, char *out, size_t size);
// On the screen's task: her words or her demo on the screen (the screen stays on while they are)
bool face_view_showing(void);
// The screen's brightness, kept, and shown at once unless she is lying face down (ADR-011)
void face_view_brightness(uint8_t pct);

// How the screen is turned now: 0, 90, 180 or 270
int face_view_rotation(void);

// Milliseconds since a finger last touched the screen (UINT32_MAX if never)
uint32_t face_view_touch_ago_ms(void);

// Look somewhere (left, right, up, down, or at you: centre) for hold_ms, then look around by herself again.
// False if the direction is unknown
bool face_view_look(const char *direction, uint32_t hold_ms);

// For recording: seed != 0 puts her at rest (her first expression, at you, her bangs straight and kept so) and makes
// her random choices a fixed sequence from the seed, so a recording can be made again; 0 gives them and her motion back
void face_view_fix(uint32_t seed);

// Say a text (UTF-8) in the speech bubble, typed out while her mouth talks
void face_view_say(const char *text);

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
