#ifndef REMOTE_HTTP_H
#define REMOTE_HTTP_H

#include "esp_err.h"

// The remote control over Wi-Fi: the face's commands, the display's numbers, the log, and new firmware or a new face
// uploaded without a cable. GET / lists the commands
esp_err_t remote_http_start(void);
// Its server, which the Wi-Fi set-up shares (its access point serves the provisioning app on the same port 80)
void *remote_http_server(void);

#endif  // REMOTE_HTTP_H
