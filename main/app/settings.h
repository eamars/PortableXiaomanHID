#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

// Her settings, one description each (ADR-009), for the pages on the device and the page in a browser alike: what
// each is called, which page it is on, what it takes, and how it is read and changed. Each stays stored where its
// module keeps it (her agent's switch and the screen's turning in their NVS keys, her engine in /h/settings.json)

typedef enum {
    SETTING_SWITCH,   // "on" or "off"
    SETTING_CHOICE,   // one of `choices`
    SETTING_TEXT,     // typed (in a browser)
    SETTING_NUMBER,   // typed digits
    SETTING_ACTION,   // done when set (any value); `careful` ones ask first
    SETTING_STATUS,   // read only
    SETTING_SECRET,   // typed (in a browser), never shown back: its get says "set" or "not set"
} setting_kind_t;

typedef struct {
    const char *key;      // "her.agent"
    const char *page;     // "Her"
    const char *label;    // "Her agent"; a status may have none, when its value names each line itself
    const char *about;    // one line on what it does
    setting_kind_t kind;
    bool careful;         // asks before it is done or changed
    // A choice's options, filled into out as NUL-separated labels ending with ""; returns how many
    int (*choices)(char *out, size_t size);
    void (*get)(char *out, size_t size);
    bool (*set)(const char *value, char *err, size_t err_size);
    const char *ask;      // a careful change's question, %s its new value ("on"/"off" for a switch; otherwise
                          // "<label>: <value>?")
} setting_t;

// Every setting, in page order
const setting_t *settings_all(size_t *count);
const setting_t *settings_find(const char *key);

// The task that makes every change (they are stored in flash: see settings.c)
void settings_start(void);

// Change a setting by its key (an action: do it), and wait for it to be made. False, with why in err, if it is
// unknown, or the value is not one it takes
bool settings_set(const char *key, const char *value, char *err, size_t err_size);
// The same, saying who changes it, in words ("you": she herself; "the remote control"), for a setting whose change
// she is told of (her wardrobe); settings_set is the owner on a settings page. While a setter runs, on the settings'
// task, settings_changed_by says it ("" for the owner)
bool settings_set_by(const char *key, const char *value, const char *by, char *err, size_t err_size);
const char *settings_changed_by(void);

// The same without waiting, for the screen's task: the page shows the change once it is made; a refusal is logged
void settings_change(const char *key, const char *value);

#endif  // SETTINGS_H
