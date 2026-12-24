#ifndef RTT_H
#define RTT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Her round trip (ADR-012): from what happened to her to her first response on the screen, timed on the device. One
// record per turn of hers: when the event was, when her turn began, her engine's first token, and for each thing she
// shows (the thinking face, her own face, her words) when it was asked for and the first frame drawn after it was
// applied. Read over the network (GET /rtt)

typedef enum { RTT_THINK, RTT_FACE, RTT_WORDS, RTT_SHOWS } rtt_show_t;

// Her turn begins: what started it ("event" or "chat"), its words, when it happened (esp_timer µs), and whether the
// screen was dark
void rtt_begin(const char *cause, const char *what, int64_t at_us, bool dark);
// Her engine's first token (thinking or words), the first time only
void rtt_token(void);
// Words of hers came from her engine
void rtt_word(void);
// On the screen's task: all of her words that came are printed. Called again when more came: the last time counts
void rtt_said(void);
// She asks the screen for one of her shows, the first time in this turn only; `name` for her face
void rtt_ask(rtt_show_t show, const char *name);
// On the screen's task: a show asked for is applied now (the face set, the bubble filled)
void rtt_applied(rtt_show_t show);
// On the screen's task: a refresh that drew something, started at `start_us`, finished now
void rtt_frame(int64_t start_us);
// Her turn ends
void rtt_end(bool answered);

// The records from position `from`, one JSON object a line; *next is where the next read starts
size_t rtt_read(uint32_t from, char *out, size_t size, uint32_t *next);

#endif  // RTT_H
