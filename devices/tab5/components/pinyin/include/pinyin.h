#pragma once

#include <stdbool.h>
#include <stddef.h>

// Chinese typed as pinyin: letters in, the words they can mean out. Around Google's engine (google/), which learns the words
// picked. One text is typed at a time; from any task. Words are UTF-8

#ifdef __cplusplus
extern "C" {
#endif

#define PINYIN_WORDS_MAX 160        // the longest text it gives, with its end

// Its dictionary (google/dict_pinyin.dat), and the file of what it learned, made when there is none
bool pinyin_open(const char *dictionary, const char *learned);
bool pinyin_ready(void);

// A letter a to z, or ' between two syllables. A sentence may go on as long as it likes: the engine reads nine syllables, so
// beyond that its first words are taken as they are likeliest, and given in `out` ("" as a rule)
void pinyin_add(char c, char *out, size_t size);
// Takes back the last pick, or else the last letter
void pinyin_back(void);
void pinyin_clear(void);
// Whether anything is being typed
bool pinyin_typing(void);

// What is being typed, as the line shows it: the words picked so far, then the letters, a space between syllables
void pinyin_line(char *out, size_t size);
// The letters alone, as they were typed
void pinyin_letters(char *out, size_t size);

// The i-th thing the letters can mean, the likeliest first. False: there are no more
bool pinyin_candidate(int i, char *out, size_t size);
// Picks it. True when that was the last to pick: the whole of the words in out, and letters that were no pinyin are typed on.
// False: there is more to pick
bool pinyin_pick(int i, char *out, size_t size);

// Writes what it learned since the last time; false: nothing was. Takes a while: not on the screen's task
bool pinyin_save(void);

#ifdef __cplusplus
}
#endif
