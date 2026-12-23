#ifndef STANDBY_H
#define STANDBY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// The screen's state (ADR-012): Awake; Dimming, its last 10 s before dark at the lowest brightness; Dark, the panel
// out, nothing drawn, her face's clock stopped. It is the screen's alone: Wi-Fi, the sensor, her agent, the web
// interface, touch and keys go on in every state. Dark after "Screen off after" with nobody with her, or at once laid face
// down; lit by someone with her (standby_activity) or something to show (standby_show), and never dark while a question or an
// upload is on the screen, or what the device says holds it. Each change is an event in her feed (going
// dark a quiet one, which starts no turn) and a record of its timing (GET /standby). Any task may call these; the
// change happens on the screen's task

typedef enum { STANDBY_AWAKE, STANDBY_DIMMING, STANDBY_DARK } standby_state_t;

// What the device supplies; all of it is called on the screen's task
typedef struct {
    int (*brightness)(void);        // the brightness set, in percent
    void (*light)(int percent);     // the panel's light goes there; 0: out, in fade_ms
    uint32_t fade_ms;
    int dimmed;                     // the light in the last seconds before dark, in percent
    void (*dark)(bool dark);        // once the light is out: the panel asleep and nothing drawn; or lit and drawn again
    const char *(*holds)(void);     // what of its own on the screen keeps it on, in words; NULL: nothing
} standby_device_t;

// After the face starts (from the start-up). `device` is kept, not copied
void standby_start(const standby_device_t *device);

// GET and POST /standby, after web_start
esp_err_t standby_web_start(void);

// Her body: lying face down and still (true), or lifted again (false)
void standby_face_down(bool down);

// Someone is with her: a touch, the power button, her body picked up, knocked, moved. `cause` is a clause for her
// feed ("someone touched it", "you were knocked on"): it is said there quietly when it lights the screen from dark
void standby_activity(const char *cause);

// A finger on the screen, as the screen's task reads it (`waking`: the input's own flag, false at start): whether this
// read must reach nothing. A press that starts while the screen is dark is the waking touch: it lights the screen, and
// until it is lifted reaches nothing, neither her face nor her agent. Only a touch: the button and her body still wake
// her with an event of their own. Every touch input passes it (display_input_gate), the remote control's too
bool standby_waking_touch(bool pressed, bool *waking);

// A key, as the screen's task takes it (`held`: it repeats because it is held): the same. The key that lights a dark
// screen does nothing else, however long it is held
bool standby_waking_key(bool held);

// Something to show: lights the screen and counts as someone with her (the remote control showing something, her
// settings for the screen changed)
void standby_show(const char *cause);

standby_state_t standby_state(void);

// "Screen off after", seconds (0: never), kept in NVS
int32_t standby_off_s(void);
bool standby_set_off_s(int32_t seconds);
// The same as a setting (settings.h)
int standby_off_choices(char *out, size_t size);
void standby_off_get(char *out, size_t size);
bool standby_off_set(const char *value, char *err, size_t err_size);

// The state as JSON: state, why it is so, seconds in it, the last change's cause
void standby_describe(char *out, size_t size);

// On the screen's task: a refresh that drew something, started at start_us (for the first frame after lighting)
void standby_frame(int64_t start_us);

// The transitions from position `from`, one JSON object a line; *next is where the next read starts
size_t standby_read(uint32_t from, char *out, size_t size, uint32_t *next);

#ifdef __cplusplus
}
#endif

#endif  // STANDBY_H
