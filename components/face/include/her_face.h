#ifndef HER_FACE_H
#define HER_FACE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "lvgl.h"

// Her, alive, on any device: she blinks and looks around by herself, shows an expression, rests on her mood, talks,
// wears what she is told to. She is composed from her layers (face_layers.h) into the device's frame. The device's view
// shows that frame, opens the layout (face_layers_open) and runs her clock.

// ---- For the view that shows her, on the screen's task ----

// She starts, at rest, looking at you: `picture` is the image that shows her frame, redrawn where she changes. Her
// expressions and how she moves are read from her pack; false if it has none
bool her_face_begin(lv_obj_t *picture);
void her_face_end(void);

// Her clock, every 10 ms. `speaking`: her words are on the screen; an emotion waits for them to go
void her_face_tick(uint32_t now, bool speaking);

// Compose what changed, or all of her (a layout just opened). Held, she is not composed: the view draws her another way
void her_face_show(bool all);
void her_face_hold(bool held);

// Her mouth, while her words appear: talking on, a mouth now and then (at every tick), off. And her words have gone from
// the screen: the emotion she showed stays a while longer
void her_face_talking(bool on);
void her_face_talk(uint32_t now);
void her_face_spoke(uint32_t now);

// One of her expressions by number, for a demo
void her_face_show_nth(unsigned n, uint32_t now);

// The screen dark and her clock stopped, and running again
void her_face_set_dark(bool dark);
bool her_face_dark(void);

// Called when an expression asked for (her_face_express) is on her face
void her_face_on_shown(void (*cb)(const char *name));

// ---- For any task: each is a command the screen's task runs (screen.h) ----

// An emotion: neutral, smile, happy, laugh, wink, shy, surprised, thinking, sad, pout, sleepy, dizzy. It shows for
// 20 s, or while she speaks and 20 s after, then her face goes back to her mood. A moment (happy with closed eyes,
// laugh, wink, surprised, dizzy) shows for a second or two and settles first. False if unknown
bool her_face_express(const char *name);

// Her mood's expression, which her face rests on (ADR-004)
bool her_face_mood(const char *name);

// End the emotion shown now: her face goes back to her mood
void her_face_settle(void);

// Look somewhere (left, right, up, down, or at you: centre) for hold_ms, then look around by herself again.
// False if the direction is unknown
bool her_face_look(const char *direction, uint32_t hold_ms);

// The motion her body feels, across the screen (to the right): its acceleration without gravity (m/s²) and gravity's
// share. Her bangs swing with it. Any task, no lock: the latest values are used
void her_face_motion(float ax, float hang);

// Push her bangs across as if moved (px/s), to see them swing without moving the device
void her_face_nudge(float vx);

// For recording: seed != 0 puts her at rest (her first expression, at you, her bangs straight and kept so) and makes
// her random choices a fixed sequence from the seed, so a recording can be made again; 0 gives them and her motion back
void her_face_fix(uint32_t seed);

// Her state, as the inside of a JSON object (no braces): her mood, her expression, where she looks, what she wears. False
// while she is not on the screen
bool her_face_status(char *buf, size_t size);

// ---- Her wardrobe (ADR-013) ----

typedef enum { WEAR_OUTFIT, WEAR_ACCESSORY, WEAR_MAKEUP, WEAR_KINDS } wear_kind_t;

// What her pack offers and what she wore, before she starts. It may read flash: not on the screen's task
void her_face_dress(void);

// Put on an outfit, accessory or look of makeup of hers by name ("none": no accessory, no makeup), fading from what she
// wore. False, with the reason in err, for an item she does not have. It may read flash: on the settings' task (her
// `wardrobe.*`). `by`: who changes it, in words ("you": she herself; NULL or "": the owner on a settings page), for the
// event she is told (her own change goes in her feed quietly)
bool her_face_wear(wear_kind_t kind, const char *item, const char *by, char *err, size_t err_size);

// Her wardrobe as lines "<kind><TAB><name><TAB><what it is>", for her agent's dress tool; what she wears, in words; both
// as JSON (each item's name, kind, whether it is her own outfit, what it is)
size_t her_face_wardrobe_text(char *out, size_t size);
void her_face_worn_words(char *out, size_t size);
size_t her_face_wardrobe(char *buf, size_t size);

// What she was last told to wear of a kind ("" for none); false for a face without a wardrobe
bool her_face_worn(wear_kind_t kind, char *out, size_t size);

// Her items of a kind (but for outfits with "none" first) as a setting's choices: NUL-separated, ending with ""
int her_face_wardrobe_items(wear_kind_t kind, char *out, size_t size);

#endif  // HER_FACE_H
