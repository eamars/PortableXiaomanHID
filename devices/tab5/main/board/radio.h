#pragma once

// The Tab5's radio is a second chip, a C6, reached through ESP-Hosted. Its own firmware is put on it by the planning
// station, never by this; the Wi-Fi network is kept on it, one for every application

// Start it in its own task, then call `up` there. A C6 that does not answer is said, and `up` not called
void radio_start(void (*up)(void));

// What it is doing, in words: "starting", "up, version 3.1.0", "does not answer"
const char *radio_state(void);
