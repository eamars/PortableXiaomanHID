#ifndef HER_H
#define HER_H

#include <stdbool.h>
#include <stddef.h>

// Her agent harness on the unit (ADR-003): her storage on the `harness` partition at /h, and a task that runs her
// turns against the engine in /h/settings.json, one message at a time, and compacts after a quiet time. Her face
// shows what she does; the chat is kept as text for the remote control's chat page.

#define HER_ROOT "/h"

// Mounts her storage and starts her task (after Wi-Fi). Without settings she says so in the chat
void her_start(void);

// A message for her, or a harness command: /compact, /status, /reload. False if her inbox is full
bool her_send(const char *text);

// The chat from position `from` (a client starts at 0): fills buf, sets *next for the following read, and returns
// the bytes written. Positions count from her start; a position from before a restart reads from the oldest kept
size_t her_chat_read(size_t from, char *buf, size_t size, size_t *next);

// Whether she is working on a message
bool her_busy(void);

// Her agent answers what happens to her and the chat (true, the default), or not: another agent drives the unit over
// the network, reading her events and setting her face (ADR-008). Kept across restarts. Turned on, she is told only of
// what happens from then on
void her_set_on(bool on);
bool her_on(void);

#endif  // HER_H
