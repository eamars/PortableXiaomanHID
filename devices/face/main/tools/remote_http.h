#ifndef REMOTE_HTTP_H
#define REMOTE_HTTP_H

#include <stdbool.h>

#include "esp_err.h"

// The remote control over Wi-Fi: the face's commands, the display's numbers, the log, and new firmware or a new face
// uploaded without a cable. GET / lists the commands
esp_err_t remote_http_start(void);
// Where its server's handle is kept (an httpd_handle_t *, as the Wi-Fi set-up takes it: protocomm reads the handle
// through it), which the set-up shares: its access point serves the provisioning app on the same port 80
void *remote_http_server(void);
// Whether it serves (the check of a new firmware asks)
bool remote_http_running(void);

// Whether a firmware or face upload is coming in (the screen stays on while it does, ADR-012)
bool remote_http_uploading(void);

#endif  // REMOTE_HTTP_H
