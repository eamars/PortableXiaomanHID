#pragma once

#include <stdbool.h>

#include "esp_err.h"

// The SD card, which holds everything of hers (ADR-015): her pictures, her fonts, her memory
#define CARD_ROOT "/sdcard"
#define HER_FOLDER CARD_ROOT "/xiaoman"

// The card up, whatever a restart left it doing; an error with no card
esp_err_t card_start(void);

typedef enum { CARD_NONE, CARD_NOT_HERS, CARD_READY } card_state_t;

// No card; a card without her folder; or hers
card_state_t card_state(void);
