#ifndef WIFI_H
#define WIFI_H

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

// The unit on the owner's Wi-Fi, as a station, with the network it was given before (kept by the Wi-Fi driver in
// NVS; the Open Weapon Mount Computer's firmware sets it up). It reconnects by itself, and answers to xiaoman-<n>.local
esp_err_t wifi_init(void);
// The unit's number (ADR-009): 7 digits from the Bluetooth MAC, as the Open Weapon Mount Computer's
const char *wifi_unit_number(void);
// The unit's name on the network, "xiaoman-<n>" (its mDNS name without .local)
const char *wifi_name(void);

bool wifi_connected(void);

// The name, address and signal, as a JSON object
size_t wifi_status(char *buf, size_t size);

#endif  // WIFI_H
