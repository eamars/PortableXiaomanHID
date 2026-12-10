#ifndef POWER_H
#define POWER_H

#include <stdbool.h>
#include <stddef.h>
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

// The PMIC (AXP2101 on the first I2C bus), read only (ADR-004): the battery, the charger, USB power. Start-up turns
// on its voltage measurements and writes nothing else, so the chip keeps the power settings it has.

// False when the PMIC does not answer
bool power_start(i2c_master_bus_handle_t bus);

// The power now, in words: the battery's charge and voltage, charging or not, USB power. Empty without a PMIC
void power_describe(char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // POWER_H
