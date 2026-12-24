#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"
#include "esp_http_server.h"

// Her settings, one description each (ADR-009), for the pages on the device and the page in a browser alike: what
// each is called, which page it is on, what it takes, and how it is read and changed. Each stays stored where its
// module keeps it (her agent's switch in its NVS key, her engine in her storage's settings.json). Her own and the Wi-Fi's are
// every device's; each device adds the pages only it has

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
// Whether it is changed on the device itself only
bool settings_here(const setting_t *s);

// What the device supplies
typedef struct {
    const setting_t *own;           // its own settings, after the shared ones
    size_t own_count;
    // What is hers alone to change on this device beside her clothes (settings_hers): of each only its key and set
    const setting_t *hers;
    size_t hers_count;
    const char *here_page;          // the page whose settings are changed on the device itself only: over the network they are
                                    // shown. NULL: none
    // Where the faces lie at hand and hers changes with her character: whether that character has one, and hers from now on.
    // NULL: her face is uploaded by itself
    bool (*has_face)(const char *character);
    void (*put_on_face)(const char *character);
} settings_device_t;

// The table, and the task that makes every change (they are stored in flash: see settings.c). `device` is kept. Before
// anything reads a setting
void settings_start(const settings_device_t *device);

// The requests for them over the network, and the page in a browser; after web_start
esp_err_t settings_web_start(void);
// Whether a request may change what is hers alone: only while her own agent is off, for another agent that drives her.
// False: it has been answered
bool settings_web_hers(httpd_req_t *req);

// Change a setting by its key (an action: do it), and wait for it to be made. False, with why in err, if it is
// unknown, or the value is not one it takes
bool settings_set(const char *key, const char *value, char *err, size_t err_size);
// What is hers alone to change (the owner's decision): "outfit", "accessory", "makeup", and what the device adds. On no
// settings page, and no request for the settings reaches it; only the agent that drives her does. `by`: who that is, in
// words ("you": her own agent), for what she is told. While a setter runs, on the settings' task, settings_changed_by
// says it
bool settings_hers(const char *key, const char *value, const char *by, char *err, size_t err_size);
const char *settings_changed_by(void);

// Put on an item of her wardrobe by her own choice: her dress tool
bool settings_dress(const char *kind, const char *item, char *err, size_t err_size);

// The same without waiting, for the screen's task: the page shows the change once it is made; a refusal is logged. `done`
// (or NULL) is told how it went, on another task: whether it was made, and if not, why
typedef void (*settings_done_t)(bool ok, const char *err);
void settings_change(const char *key, const char *value, settings_done_t done);

// ---- For a device's own settings ----

// A choice's options as `choices` gives them, from `n` names `stride` bytes apart: a list of names, or the first member of
// each row of a table
int settings_names(const char *const *first, size_t stride, size_t n, char *out, size_t size);
#define SETTINGS_NAMES(table, out, size) \
    settings_names(&(table)[0].name, sizeof (table)[0], sizeof (table) / sizeof (table)[0], out, size)
#define SETTINGS_LIST(list, out, size) \
    settings_names(list, sizeof (list)[0], sizeof (list) / sizeof (list)[0], out, size)

// The firmware's version, and a restart, for its page about itself
void settings_version(char *out, size_t size);
bool settings_restart(const char *value, char *err, size_t err_size);

#endif  // SETTINGS_H
