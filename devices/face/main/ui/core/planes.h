#pragma once

// What is over her face, as a plane apart from her (ADR-010): the power button's menu, her settings, her speech
// bubble, and her question's card. Each says where it covers her opaquely; her face composes only where nothing
// does, and where a plane stops covering her she is composed there then, once. On the screen's task only.

#include <stdbool.h>

#include "lvgl.h"

typedef enum {
    PLANE_MENU,
    PLANE_SETTINGS,
    PLANE_BUBBLE,
    PLANE_CARD,         // her question (question_card.c)
    PLANE_COUNT,
} plane_t;

// Where a plane covers her opaquely now, in the screen's coordinates as it is turned; NULL when it covers nothing.
// Its rounded or soft edges are not in it
void planes_cover(plane_t plane, const lv_area_t *opaque);

// The same for a plane over the whole screen (a page)
void planes_cover_screen(plane_t plane, bool covers);

// The areas covered now; returns how many (at most PLANE_COUNT)
int planes_covered(lv_area_t *out);

// Whether the whole screen is covered
bool planes_cover_all(void);

// Called when a plane stops covering an area (or covers less of it): her face composes it
void planes_on_uncover(void (*cb)(const lv_area_t *area));
