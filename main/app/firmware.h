#pragma once

#include <stddef.h>

// After a new firmware arrives over Wi-Fi: kept once it shows it works, else the bootloader starts the one before.
// Call at the end of the start-up, once the screen, Wi-Fi and the remote control are started
void firmware_check_start(void);

// {"state":"kept"|"checking","failed":"<version> <elf_sha256>"|null}: failed names a firmware that did not work and was replaced
void firmware_status(char *out, size_t size);

// Restarts the unit half a second from now, so the answer to whoever asked for it gets out first
void firmware_restart_soon(void);
