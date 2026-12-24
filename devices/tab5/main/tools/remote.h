#pragma once

#include "esp_err.h"

// The web interface on the Tab5: what every device serves (web.h) and its own requests. GET / lists them
esp_err_t remote_start(void);
