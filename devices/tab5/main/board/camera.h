// The Tab5's camera (an SC202CS behind the chip's own image processor): on only while a picture is taken.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

// What taking the last picture took, for the remote control
typedef struct {
    int width, height;
    uint32_t start_ms, first_ms, take_ms;  // the camera switched on; its first picture; the one taken
} camera_took_t;

// From the start-up, on the core that started the screen. Who shows that the camera is on: called before it is switched on and once it is off, from the task that asked for the
// picture. False: it could not be shown, and no picture is taken
void camera_start(bool (*shown)(bool on));

// A picture as a JPEG, `*jpeg` to be freed by the caller; `small`: half as wide and high. Takes a second or two: the light is measured over its first pictures
esp_err_t camera_take(bool small, uint8_t **jpeg, size_t *size, camera_took_t *took);
