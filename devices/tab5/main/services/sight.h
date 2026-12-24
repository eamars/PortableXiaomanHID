#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The camera, with its permission (permission.h): every picture comes through here, whoever wants it

// From the start-up
void sight_start(void);

typedef enum { SIGHT_SEEN, SIGHT_NOT_ALLOWED, SIGHT_FAILED } sight_t;

// A picture as a JPEG, `*jpeg` to be freed; `small`: half as wide and high
sight_t sight_take(bool small, uint8_t **jpeg, size_t *size);

// Her tool (hx.h, hx_ui_t's see): she looks, or asks whether she may
bool sight_see(const char *asking, void (*picture)(void *ctx, const uint8_t *jpeg, size_t size), void *ctx, char *out,
               size_t out_size);
