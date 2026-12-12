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

// Waits for the changes to her storage in progress, at most 2 s, and holds new ones: before the unit goes down. Every
// restart does it by itself (a shutdown handler); power off calls it (ADR-010)
void her_storage_stop(void);

// Whether she is working on a message
bool her_busy(void);

// Her agent answers what happens to her and the chat (true, the default), or not: another agent drives the unit over
// the network, reading her events and setting her face (ADR-008). Kept across restarts. Turned on, she is told only of
// what happens from then on
void her_set_on(bool on);
bool her_on(void);
// One of her settings in /h/settings.json ("host", "port", "model", "character", "tz", ...) as text; "" if unset
void her_setting(const char *key, char *out, size_t size);
// Change one (a number for "port"), keeping the rest of the file, and reload her. False, with why in err, if not
bool her_set_setting(const char *key, const char *value, char *err, size_t err_size);
// Her engine as one URL ("https://api.anthropic.com/v1/messages"), from and into her settings' host, port, path and
// tls (ADR-011); "" if none
void her_engine_url(char *out, size_t size);
// The unit's time zone, POSIX form, kept in NVS: set at start (before anything reads the clock), read, changed
void her_zone_start(void);
void her_zone(char *out, size_t size);
bool her_set_zone(const char *posix, char *err, size_t err_size);
// Her window in tokens, her budget following it
bool her_set_window(const char *value, char *err, size_t err_size);
bool her_set_engine_url(const char *url, char *err, size_t err_size);
// Her engine's key, kept in NVS, never in her storage nor shown: "set" or "not set"; an empty key clears it
void her_engine_key_state(char *out, size_t size);
bool her_set_engine_key(const char *key, char *err, size_t err_size);
// The characters on her storage by name ("Claude-chan", from her file's "You are Claude-chan: ..."), each followed by
// a NUL, the list ending with ""; returns how many
int her_characters(char *out, size_t size);
// The character she runs, by name ("" if none)
void her_character(char *out, size_t size);
// Run the character of that name (her settings' "character" becomes its file), and reload her
bool her_set_character(const char *name, char *err, size_t err_size);

#endif  // HER_H
