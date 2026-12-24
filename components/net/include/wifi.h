#ifndef WIFI_H
#define WIFI_H

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

// The unit on the owner's Wi-Fi (ADR-009): with a network stored (the Wi-Fi driver keeps it), it joins it and
// reconnects by itself, answering to xiaoman-<n>.local; with none, it waits to be set up by Espressif's provisioning
// app, which reads the QR code (wifi_setup_code) and gives it the network through its access point XIAOMAN_<n>, as the
// Open Weapon Mount Computer's firmware is set up
esp_err_t wifi_init(void);
// The unit's number (ADR-009): 7 digits from the Bluetooth MAC, as the Open Weapon Mount Computer's
const char *wifi_unit_number(void);
// The unit's name on the network, "xiaoman-<n>" (its mDNS name without .local)
const char *wifi_name(void);
bool wifi_connected(void);
// Waiting for a network from the provisioning app
bool wifi_setting_up(void);
// The QR code's text for the provisioning app, and the access point it names
void wifi_setup_code(char *buf, size_t size);
const char *wifi_setup_name(void);
// In words: "Connected to <network>", "Connecting to ...", "Waiting for set-up", "Off", ...
void wifi_state(char *buf, size_t size);
// Its address on the network, or "none"
void wifi_address(char *buf, size_t size);
// Wi-Fi on or off, kept across restarts (off: no agent, no remote control until it is on again)
bool wifi_on(void);
void wifi_set_on(bool on);
// Forget the network and restart into set-up
void wifi_forget(void);
// The name, state, address and signal, as a JSON object
size_t wifi_status(char *buf, size_t size);

#endif  // WIFI_H
