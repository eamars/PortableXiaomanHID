#ifndef HER_TOUCH_H
#define HER_TOUCH_H

#include <stdint.h>

#include "lvgl.h"

// A finger on her, told to her agent in words (ADR-008): where on her, from her pack's map of the layout she is drawn in, and
// how: tapped, how often, held, stroked. On the screen's task, but for her_touch_ago_ms

// The layout she is in now, and its size on the screen, whose left top corner is the screen's
typedef const char *(*her_touch_layout_t)(int *w, int *h);

// Fingers on `obj` are fingers on her, or no longer
void her_touch_watch(lv_obj_t *obj, her_touch_layout_t layout);
void her_touch_unwatch(lv_obj_t *obj);

// At every tick of her clock: taps are told once no other follows
void her_touch_tick(uint32_t now);

// As if a finger went from `from` to `to` in `ms`
void her_touch_made(lv_point_t from, lv_point_t to, uint32_t ms);

// Milliseconds since a finger was last on her (UINT32_MAX if never). Any task
uint32_t her_touch_ago_ms(void);

#endif  // HER_TOUCH_H
