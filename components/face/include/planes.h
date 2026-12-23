#pragma once

// What is over her face, as a plane apart from her (ADR-010): a menu, her settings, her words. Each device numbers its
// own, from 0. Each says where it covers her opaquely; her face composes only where nothing
// does, and where a plane stops covering her she is composed there then, once. On the screen's task only.

#include <stdbool.h>

#include "lvgl.h"

#define PLANES_MAX 8
typedef unsigned plane_t;

// Where a plane covers her opaquely now, in the screen's coordinates as it is turned; NULL when it covers nothing.
// Its rounded or soft edges are not in it
void planes_cover(plane_t plane, const lv_area_t *opaque);

// The same for a plane over the whole screen (a page)
void planes_cover_screen(plane_t plane, bool covers);

// The areas covered now; returns how many (at most PLANES_MAX)
int planes_covered(lv_area_t *out);

// Whether the whole screen is covered
bool planes_cover_all(void);

// Called when a plane stops covering an area (or covers less of it): her face composes it
void planes_on_uncover(void (*cb)(const lv_area_t *area));

// `r` less the rectangles in `skip`, into up to `max` rectangles; -1 if they do not fit. And where a and b overlap, into
// out; false if they do not
int planes_less(const lv_area_t *r, const lv_area_t *skip, int skip_n, lv_area_t *out, int max);
bool planes_overlap(lv_area_t *out, const lv_area_t *a, const lv_area_t *b);
