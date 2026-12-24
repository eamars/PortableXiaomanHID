#include "pace.h"

#define LETTERS_S 32
#define LETTERS_CJK 3               // a character of Chinese counts as this many
#define CATCH_UP_LETTERS 150        // this many waiting: twice as fast


size_t pace_next(const char *s, size_t at) {
    at++;
    while (((unsigned char) s[at] & 0xC0) == 0x80) {
        at++;
    }
    return at;
}


static int letters(const char *s) {
    return (unsigned char) *s >= 0xE3 ? LETTERS_CJK : 1;        // its first byte: U+3000 and up
}


size_t pace_words(const char *words, size_t n, size_t shown, float *due, uint32_t ms) {
    if (shown >= n) {
        *due = 0;
        return n;
    }
    float waiting = 0;
    for (size_t i = shown; i < n; i = pace_next(words, i)) {
        waiting += letters(words + i);
    }
    *due += (float) ms / 1000 * LETTERS_S * (1 + waiting / CATCH_UP_LETTERS);
    while (shown < n && *due >= letters(words + shown)) {
        *due -= letters(words + shown);
        shown = pace_next(words, shown);
    }
    return shown;
}
