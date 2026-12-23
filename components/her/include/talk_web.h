#pragma once

#include "esp_err.h"

// Talking to her over the network, the same on every device: the chat page and the chat, her questions, her agent on or
// off, the files of her storage, her round trip. After web_start
esp_err_t talk_web_start(void);
