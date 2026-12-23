#pragma once

#include <stdbool.h>

// The battery charged while the Tab5 is on, and the 5 V its keyboard runs on. After the screen: the board package's
// I2C bus is up then
void power_start(void);

typedef struct {
    int percent;            // from its voltage
    bool charging;          // current flows into it
    bool draining;          // current flows out of it
} battery_t;

// The battery now, read at most once a second; false if its monitor does not answer. Any task
bool power_battery(battery_t *out);
