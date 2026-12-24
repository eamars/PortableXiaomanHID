#pragma once

#include <stddef.h>
#include <stdint.h>

// How fast her words appear on a screen, letter by letter, the same on every device (ADR-016): faster the more of them
// wait, so she never falls far behind her engine

// The first letter after `at` in a UTF-8 text
size_t pace_next(const char *s, size_t at);

// How many bytes of her words to show now, `shown` of the `n` until now, `ms` later. `due`: what is left over between two calls;
// 0 at the start of a text
size_t pace_words(const char *words, size_t n, size_t shown, float *due, uint32_t ms);
