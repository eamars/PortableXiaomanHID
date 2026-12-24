#pragma once

#include "esp_err.h"

// The web interface's requests about her, the same on every device: /events, /faces, /express, /look, /wardrobe, /nudge and
// /clock (a recording of her, frame by frame). After web_start
esp_err_t her_web_start(void);
