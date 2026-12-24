#pragma once

#include <stdbool.h>
#include <stddef.h>

// What may be used here only with permission (ADR-015): off until somebody at the Tab5 allows it, in the settings or when she asks for
// it on the screen. No setting and no answer over the network gives one; the remote control's stand-in for a finger can
typedef enum { PERMISSION_CAMERA, PERMISSIONS } permission_t;

// Before the settings are read
void permission_start(void);

// Whether it may be used now
bool permission_given(permission_t what);
// It was used: one given once is off again
void permission_used(permission_t what);

// She asks for it, with her own words on the screen and the answers under them. Returns at once, with what to tell her in
// out; the answer comes as something that happens to her. False if she may not ask now: after a no, or no answer, not
// before somebody writes to her again
bool permission_ask(permission_t what, const char *words, char *out, size_t size);

// As settings
int permission_choices(char *out, size_t size);
void permission_camera_get(char *out, size_t size);
bool permission_camera_set(const char *value, char *err, size_t err_size);
void permission_all_off(void);
