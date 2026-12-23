#pragma once

#include <stddef.h>

// The keyboard's two lights (ADR-015): the left one says how she is, the right one how the Tab5 is, by a colour code. After
// the keyboard and her agent are started
void lights_start(void);

// What each shows, in words, as JSON
void lights_status(char *out, size_t size);
