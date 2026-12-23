#ifndef REMOTE_HTTP_H
#define REMOTE_HTTP_H

#include "esp_err.h"

// The remote control over Wi-Fi: what every device serves (web.h), and her commands on this one: her face, her body, her
// settings, her agent, a new face uploaded without a cable. GET / lists them
esp_err_t remote_http_start(void);

#endif  // REMOTE_HTTP_H
