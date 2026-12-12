#ifndef POWER_H
#define POWER_H

#include <stdbool.h>
#include <stddef.h>
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

// The PMIC (AXP2101 on the first I2C bus): the battery, the charger, USB power (ADR-004), and the power button and
// power off (ADR-009, as the Open Weapon Mount Computer's PMIC service). Start-up turns on its voltage measurements and
// the button's interrupts, with the Open Weapon Mount Computer's button times (a press of 128 ms starts the unit, a
// hold of 1 s is a long press, 10 s restarts it); its charge settings stay as the chip has them. Its task is the
// only code that talks to the chip.

// False when the PMIC does not answer
bool power_start(i2c_master_bus_handle_t bus);

// The power now, in words: the battery's charge and voltage, charging or not, USB power. Empty without a PMIC
void power_describe(char *out, size_t size);
// The battery for a status line: its percent (0-100); 101 on USB power with no battery; -1 with no reading
int power_level(void);
// Called (on the power task) when the power button is held for a second
void power_on_long_press(void (*cb)(void));
// Shut the unit down (on the power task): the button starts it again
void power_off(void);

#ifdef __cplusplus
}
#endif

#endif  // POWER_H
