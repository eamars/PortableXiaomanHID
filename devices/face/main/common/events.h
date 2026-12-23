#ifndef EVENTS_H
#define EVENTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What happens to her, in words (ADR-008): one feed, read by her own agent and by any other over the network. Each
// event is a clause about her ("you were knocked on", "someone tapped your nose twice"), stamped with the time. Any
// task may call these.

// An event, printf-style. Whoever events_on_add named is told
void events_add(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// The same, quiet: in the feed for whoever reads it, but nobody is told now (her own agent reads it with what comes
// next): news that asks for no answer, as her screen going dark (ADR-012)
void events_add_quiet(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// The events from position `from` on (a reader starts at 0; positions count from start), one a line, "HH:MM:SS what",
// in local time. Fills out, sets *next for the following read, and returns the bytes written. A position older than
// the oldest kept event reads from the oldest
size_t events_read(uint32_t from, char *out, size_t size, uint32_t *next);

// The same events as one sentence for her turn: "at 14:02 you were knocked on; at 14:02 someone ...". False if none.
// As many as the sentence holds, whole: *next is the first one left for the next sentence
bool events_sentence(uint32_t from, char *out, size_t size, uint32_t *next);

// When the first event from position `from` that told someone was added (esp_timer µs): what started her turn, not
// the quiet news before it. 0 if there is none
int64_t events_told_at_us(uint32_t from);

// When the newest event was added (esp_timer µs), 0 if there is none: how long the feed has been quiet
int64_t events_newest_us(void);

// Called (from the adding task) after each event
void events_on_add(void (*fn)(void));

#endif  // EVENTS_H
