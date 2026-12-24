#ifndef HER_H
#define HER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// Her agent harness on a device (ADR-003): her storage, and a task that runs her turns against the engine in its
// settings.json, one message at a time, and compacts after a quiet time. Her face shows what she does; the chat is kept
// as text, for the chat page in a browser and for a screen that shows it.

// What the device supplies
typedef struct {
    const char *storage;            // her storage's folder, once it is mounted
    esp_err_t (*mount)(void);
    size_t (*room)(void);           // the bytes it can hold; NULL: more than she is allowed (her settings' store_cap)
    // What she can feel of her body and her power now, in words
    void (*sensors)(char *out, size_t size);
    // Put on an item of her wardrobe ("none": take that kind off), by her own choice. False, with why in err
    bool (*dress)(const char *kind, const char *item, char *err, size_t err_size);
    // The rest may be NULL
    // The places she can be in on the screen, lines "<name><TAB><what it is>"; takes her to one, by her own choice (false,
    // with why in err); where she is now, in words. All three, or none
    const char *(*places)(void);
    bool (*go)(const char *place, char *err, size_t err_size);
    void (*where)(char *out, size_t size);
    // One picture from its camera, or her words `asking` for it put on the screen (hx.h, hx_ui_t's see)
    bool (*see)(const char *asking, void (*picture)(void *ctx, const uint8_t *jpeg, size_t size), void *ctx, char *out,
                size_t out_size);
    // Her words of this turn so far, each time more of them come (or fewer: her engine did not keep some). `whole`: no more will;
    // whole and empty: she says nothing after all. from_chat: what she answers was typed in the chat page
    void (*say)(const char *words, bool whole, bool from_chat);
    void (*working)(bool on);       // she is opening, or in a turn (true from the start until she is open)
    bool (*dark)(void);             // the screen shows nothing now
    bool earlier;                   // the chat starts with the end of her conversation from before the restart
} her_device_t;

// Mounts her storage and starts her task (after Wi-Fi). Without settings she says so in the chat. `device` is kept
void her_start(const her_device_t *device);
// Her storage's folder
const char *her_storage(void);

// A message for her, or a harness command: /compact, /status, /reload. False if her inbox is full
bool her_send(const char *text);

// The chat from position `from` (a client starts at 0): fills buf, sets *next for the following read, and returns
// the bytes written. Positions count from her start; a position from before a restart reads from the oldest kept
size_t her_chat_read(size_t from, char *buf, size_t size, size_t *next);

// Waits for the changes to her storage in progress, at most 2 s, and holds new ones: before the unit goes down. Every
// restart does it by itself (a shutdown handler); power off calls it (ADR-010)
void her_storage_stop(void);

// How many messages somebody has written to her since the start: what happened to her does not count
uint32_t her_messages(void);

// Whether she is working on a message
bool her_busy(void);
// How she is: her agent off, or not open yet; ready for you; thinking (or at her tools); her words coming; her engine did not answer the
// last time, or she could not start
typedef enum { HER_OFF, HER_READY, HER_THINKING, HER_TALKING, HER_TROUBLE } her_state_t;
her_state_t her_state(void);

// Her agent answers what happens to her and the chat (true, the default), or not: another agent drives the unit over
// the network, reading her events and setting her face (ADR-008). Kept across restarts. Turned on, she is told only of
// what happens from then on
void her_set_on(bool on);
bool her_on(void);
// One of her settings in her settings.json ("host", "port", "model", "character", "tz", ...) as text; "" if unset
void her_setting(const char *key, char *out, size_t size);
// Change one (a number for "port"), keeping the rest of the file, and reload her. False, with why in err, if not
bool her_set_setting(const char *key, const char *value, char *err, size_t err_size);
// Her engine as one URL ("https://api.anthropic.com/v1/messages"), from and into her settings' host, port, path and
// tls (ADR-011); "" if none
void her_engine_url(char *out, size_t size);
// The device's time zone, POSIX form, kept in NVS: set at start (before anything reads the clock), read, changed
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
