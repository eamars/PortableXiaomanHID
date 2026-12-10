#ifndef WARP_PROBE_H
#define WARP_PROBE_H

#include <stdbool.h>
#include <stddef.h>

// A test of the board for a Live2D-like face (ADR-001, re-opened): her base picture bent through a mesh every frame
// (a slow head tilt and breathing), drawn over her face on the whole screen, as fast as the display takes frames.
// Measures the bending's own time and the frames shown

// Start (nearest pixel, or bilinear: smoother, dearer); false if there is no face or no memory
bool warp_probe_start(bool bilinear);
void warp_probe_stop(void);

// Its numbers since it started, as a JSON object
size_t warp_probe_stats(char *buf, size_t size);

#endif  // WARP_PROBE_H
