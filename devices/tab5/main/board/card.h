#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "esp_err.h"

// The SD card, which holds everything of hers (ADR-015): her pictures, her fonts, her memory
#define CARD_ROOT "/sdcard"
#define HER_FOLDER CARD_ROOT "/xiaoman"

// The card up, whatever a restart left it doing; an error with no card
esp_err_t card_start(void);

typedef enum { CARD_NONE, CARD_NOT_HERS, CARD_READY } card_state_t;

// No card; a card without her folder; or hers
card_state_t card_state(void);

// A whole file in PSRAM, kept by the caller; NULL if it is not there, cannot be read or there is no room. At start, while
// nothing else uses the card: one that stops answering is brought up again
void *card_read(const char *path, size_t *size);
// The same later, while others use the card: tried once
void *card_read_once(const char *path, size_t *size);
